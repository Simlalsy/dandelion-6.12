// SPDX-License-Identifier: GPL-2.0
#define __aligned(n) __attribute__((aligned(n)))
#include <tee.h>
#include <teei_ioc.h>

#define CHECK(expr) _Static_assert((expr), #expr)
#define SIZE(type, n) CHECK(sizeof(struct type) == (n))
#define OFFSET(type, field, n) CHECK(__builtin_offsetof(struct type, field) == (n))

CHECK(sizeof(void *) == EXPECTED_PTR);
SIZE(init_param, 1000);
OFFSET(init_param, uuid_count, 992);
OFFSET(init_param, flag, 996);
CHECK(TEEI_CONFIG_IOCTL_INIT_TEEI == 0xc3e85403U);
CHECK(TEEI_CONFIG_IOCTL_UNLOCK == 0xc0045404U);
CHECK(CMD_KM_MEM_CLEAR == 0x5401);
CHECK(CMD_KM_MEM_SEND == 0x5402);
CHECK(CMD_KM_NOTIFY_UTD == 0x5403);
CHECK(CMD_KM_FIRST_TIME_BOOT == 0x5404);
CHECK(CMD_FP_MEM_CLEAR == 0x5401);
CHECK(CMD_FP_CMD == 0x5402);
CHECK(CMD_FP_LOAD_TEE == 0x5404);
CHECK(TEEI_VFS_NOTIFY_DRM == 0xc0045475U);
CHECK(TEEI_VFS_GET_FP_UUID == 0x50);

SIZE(tee_ioctl_version_data, 12);
SIZE(tee_ioctl_shm_alloc_data, 16);
SIZE(tee_ioctl_shm_register_fd_data, 24);
SIZE(tee_ioctl_buf_data, 16);
OFFSET(tee_ioctl_buf_data, buf_len, 8);
SIZE(tee_ioctl_param, 32);
OFFSET(tee_ioctl_param, a, 8);
OFFSET(tee_ioctl_param, b, 16);
OFFSET(tee_ioctl_param, c, 24);
SIZE(tee_ioctl_open_session_arg, 56);
OFFSET(tee_ioctl_open_session_arg, ret, 44);
OFFSET(tee_ioctl_open_session_arg, ret_origin, 48);
OFFSET(tee_ioctl_open_session_arg, params, 56);
SIZE(tee_ioctl_invoke_arg, 24);
OFFSET(tee_ioctl_invoke_arg, ret, 12);
OFFSET(tee_ioctl_invoke_arg, ret_origin, 16);
OFFSET(tee_ioctl_invoke_arg, params, 24);
SIZE(tee_ioctl_cancel_arg, 8);
SIZE(tee_ioctl_close_session_arg, 4);
SIZE(tee_iocl_supp_recv_arg, 8);
SIZE(tee_iocl_supp_send_arg, 8);
SIZE(tee_ioctl_set_hostname_arg, 16);
SIZE(tee_ioctl_shm_kern_op_arg, 16);
SIZE(capi_proxy_param, 40);
SIZE(tee_ioctl_capi_proxy_arg, 200);
OFFSET(tee_ioctl_capi_proxy_arg, params, 40);

CHECK(TEE_IOC_VERSION == 0x800ca400U);
CHECK(TEE_IOC_SHM_ALLOC == 0xc010a401U);
CHECK(TEE_IOC_OPEN_SESSION == 0x8010a402U);
CHECK(TEE_IOC_INVOKE == 0x8010a403U);
CHECK(TEE_IOC_CANCEL == 0x8008a404U);
CHECK(TEE_IOC_CLOSE_SESSION == 0x8004a405U);
CHECK(TEE_IOC_SUPPL_RECV == 0x8010a406U);
CHECK(TEE_IOC_SUPPL_SEND == 0x8010a407U);
CHECK(TEE_IOC_SET_HOSTNAME == 0x8010a408U);
CHECK(TEE_IOC_SHM_REGISTER_FD == 0xc018a408U);
CHECK(TEE_IOC_SHM_KERN_OP == 0xc010a40aU);
CHECK(TEE_IOC_CAPI_PROXY == 0xc0c8a40bU);

/* The ioctl length checks use the internal parameter stride. */
CHECK(sizeof(struct tee_param) == sizeof(struct tee_ioctl_param));
CHECK(TEE_IOCTL_PARAM_SIZE(1) == 32);
CHECK(sizeof(struct tee_ioctl_open_session_arg) + TEE_IOCTL_PARAM_SIZE(4) == 184);
CHECK(sizeof(struct tee_ioctl_invoke_arg) + TEE_IOCTL_PARAM_SIZE(4) == 152);
