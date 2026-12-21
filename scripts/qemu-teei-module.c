// SPDX-License-Identifier: GPL-2.0
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <tee_drv.h>
#include <tee_client_api.h>

#define SESSION 89
#define ORDER 4
static unsigned long pages;
static struct platform_device *parent;
static struct tee_shm_pool *pool;
static struct tee_device *endpoint;
static atomic_t opened, released, sessions, closed, invoked;

static void version(struct tee_device *dev, struct tee_ioctl_version_data *v)
{
    *v = (struct tee_ioctl_version_data){ .impl_id = 0x743839, .gen_caps = TEE_GEN_CAP_GP };
}

static int open_ctx(struct tee_context *ctx)
{
    atomic_inc(&opened);
    return 0;
}

static void release_ctx(struct tee_context *ctx)
{
    atomic_inc(&released);
}

static int open_session(struct tee_context *ctx, struct tee_ioctl_open_session_arg *arg,
                        struct tee_param *params)
{
    if (arg->num_params != 4 || ctx->data || !params)
        return -EINVAL;
    if (strcmp((char *)ctx->hostname, "t89-user") && strcmp((char *)ctx->hostname, "bta_loader") &&
        strcmp((char *)ctx->hostname, "tta"))
        return -EINVAL;
    arg->session = SESSION;
    arg->ret = TEEC_SUCCESS;
    arg->ret_origin = TEEC_ORIGIN_TRUSTED_APP;
    ctx->data = endpoint;
    atomic_inc(&sessions);
    return 0;
}

static int close_session(struct tee_context *ctx, u32 id)
{
    if (ctx->data != endpoint || id != SESSION)
        return -EINVAL;
    ctx->data = NULL;
    atomic_inc(&closed);
    return 0;
}

static int invoke(struct tee_context *ctx, struct tee_ioctl_invoke_arg *arg, struct tee_param *p)
{
    struct tee_param_memref *mem;
    u8 *s;

    if (ctx->data != endpoint || arg->session != SESSION || arg->func != 5 || arg->num_params != 4 ||
        p[0].attr != TEE_IOCTL_PARAM_ATTR_TYPE_VALUE_INOUT || p[0].u.value.a != 17 ||
        p[1].attr != TEE_IOCTL_PARAM_ATTR_TYPE_MEMREF_INOUT || p[2].attr || p[3].attr)
        return -EINVAL;
    mem = &p[1].u.memref;
    if (!mem->shm || mem->size != 5 || (mem->shm_offs && mem->shm_offs != PAGE_SIZE - 2))
        return -EINVAL;
    s = isee_shm_get_va(mem->shm, mem->shm_offs);
    if (IS_ERR(s) || IS_ERR(isee_shm_get_va(mem->shm, mem->shm_offs + 4)) || memcmp(s, "hello", 5))
        return -EINVAL;
    memcpy(s, "ACK!", 4);
    mem->size = 4;
    p[0].u.value.a = 23;
    p[0].u.value.b = 29;
    p[0].u.value.c = 0x10000001dULL;
    arg->ret = TEEC_SUCCESS;
    arg->ret_origin = TEEC_ORIGIN_TRUSTED_APP;
    atomic_inc(&invoked);
    return 0;
}

static const struct tee_driver_ops ops = {
    .get_version = version, .open = open_ctx, .release = release_ctx,
    .open_session = open_session, .close_session = close_session, .invoke_func = invoke,
};
static const struct tee_desc desc = {.name = "t89-echo", .ops = &ops, .owner = THIS_MODULE};

static int kernel_client(const char *name)
{
    struct TEEC_Context ctx = {};
    struct TEEC_Session session = {};
    struct TEEC_UUID dest = {};
    struct TEEC_Operation op = {};
    char data[] = "hello";
    u32 origin;
    int ret = -EIO;

    if (TEEC_InitializeContext(name, &ctx) != TEEC_SUCCESS)
        return -ENODEV;
    if (ctx.tee->teedev != endpoint || strcmp((char *)ctx.tee->hostname, name ?: "bta_loader"))
        goto done;
    if (TEEC_OpenSession(&ctx, &session, &dest, TEEC_LOGIN_PUBLIC, NULL, NULL, &origin) != TEEC_SUCCESS)
        goto done;
    op.paramTypes = TEEC_PARAM_TYPES(TEEC_VALUE_INOUT, TEEC_MEMREF_TEMP_INOUT, TEEC_NONE, TEEC_NONE);
    op.params[0].value.a = 17;
    op.params[1].tmpref.buffer = data;
    op.params[1].tmpref.size = 5;
    if (origin == TEEC_ORIGIN_TRUSTED_APP && session.session_id == SESSION &&
        TEEC_InvokeCommand(&session, 5, &op, &origin) == TEEC_SUCCESS &&
        origin == TEEC_ORIGIN_TRUSTED_APP && !op.session && op.params[0].value.a == 23 &&
        op.params[0].value.b == 29 && op.params[1].tmpref.size == 4 && !memcmp(data, "ACK!o", 5))
        ret = 0;
    TEEC_CloseSession(&session);
done:
    TEEC_FinalizeContext(&ctx);
    return ret;
}

static int __init t89_init(void)
{
    struct tee_shm_pool_mem_info priv, shared;
    int ret;

    if (!of_machine_is_compatible("linux,dummy-virt") || !of_property_read_bool(of_root, "t89-echo-fixture"))
        return -ENODEV;
    parent = platform_device_register_simple("t89-echo", PLATFORM_DEVID_NONE, NULL, 0);
    if (IS_ERR(parent))
        return PTR_ERR(parent);
    pages = __get_free_pages(GFP_KERNEL | __GFP_ZERO, ORDER);
    if (!pages) {
        ret = -ENOMEM;
        goto out_parent;
    }
    priv = (struct tee_shm_pool_mem_info){pages, virt_to_phys((void *)pages), PAGE_SIZE};
    shared = (struct tee_shm_pool_mem_info){pages + PAGE_SIZE, priv.paddr + PAGE_SIZE,
                                            (PAGE_SIZE << ORDER) - PAGE_SIZE};
    pool = isee_shm_pool_alloc_res_mem(&priv, &shared);
    if (IS_ERR(pool)) {
        ret = PTR_ERR(pool);
        goto out_pages;
    }
    endpoint = isee_device_alloc(&desc, &parent->dev, pool, NULL);
    if (IS_ERR(endpoint)) {
        ret = PTR_ERR(endpoint);
        goto out_pool;
    }
    ret = isee_device_register(endpoint);
    if (ret)
        goto out_endpoint;
    pr_info("T89: echo registered\n");
    /* Final dma_buf_put can run on return to userspace, before later unregister. */
    if (kernel_client(NULL) || kernel_client("tta"))
        pr_err("T89: kernel client failed\n");
    else
        pr_info("T89: kernel clients both hostnames and temporary memrefs\n");
    return 0;
out_endpoint:
    isee_device_unregister(endpoint);
out_pool:
    isee_shm_pool_free(pool);
out_pages:
    free_pages(pages, ORDER);
out_parent:
    platform_device_unregister(parent);
    return ret;
}

static void __exit t89_exit(void)
{
    isee_device_unregister(endpoint);
    isee_shm_pool_free(pool);
    free_pages(pages, ORDER);
    platform_device_unregister(parent);
    pr_info("T89: contexts=%d/%d sessions=%d/%d invokes=%d\n", atomic_read(&opened),
            atomic_read(&released), atomic_read(&sessions), atomic_read(&closed), atomic_read(&invoked));
}

module_init(t89_init);
module_exit(t89_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("QEMU-only normal-world TEEI ABI echo test without firmware calls");
