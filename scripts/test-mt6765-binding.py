#!/usr/bin/env python3
"""Validate the T78-specific binding constraints, not the full dt-schema corpus."""
import argparse
from pathlib import Path
import runpy
import struct

import jsonschema
import yaml

DT = runpy.run_path(str(Path(__file__).with_name('check-display-dtb.py')))
ID = 'mediatek,secure-id'
SOC = 'mediatek,mt6765-i2c'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path, help='trusted ACK tree with the T78 binding patch')
    parser.add_argument('dtb', type=Path, help='T79 standalone, dual-disabled DTB')
    args = parser.parse_args()
    doc = args.kernel / 'Documentation/devicetree/bindings/i2c/i2c-mt65xx.yaml'
    binding = yaml.safe_load(doc.read_text())
    props = binding['properties']
    if (not {'const': SOC} in props['compatible']['oneOf'] or
            props[ID]['$ref'] != '/schemas/types.yaml#/definitions/uint32' or
            props['clock-div']['$ref'] != props[ID]['$ref']):
        raise ValueError('missing controller match or type declarations')
    schema = {'type': 'object', 'allOf': binding['allOf'][1:], 'properties': {
              'clock-div': {'type': 'integer'}, ID: {'type': 'integer', 'enum': props[ID]['enum']},
              'mediatek,have-pmic': {'type': 'boolean'}}}
    jsonschema.Draft201909Validator.check_schema(schema)
    checker = jsonschema.Draft201909Validator(schema)
    data = args.dtb.read_bytes()
    DT['check'](data, bias=True)
    tree = DT['nodes'](data)
    aliases = tree[('', 'aliases')]
    paths = set()
    for index in range(7):
        path = tuple(aliases[f'i2c{index}'].removesuffix(b'\0').decode('ascii').split('/'))
        node = tree[path]
        if node['compatible'] != SOC.encode() + b'\0' or node['status'] != DT['DISABLED']:
            raise ValueError('unexpected MT6765 controller or enabled bus')
        if set(binding['required']) - node.keys() or 'mediatek,have-pmic' in node:
            raise ValueError('missing bus properties or unexpected PMIC side')
        instance = {'compatible': [SOC], 'clock-div': struct.unpack('>I', node['clock-div'])[0]}
        if ID in node:
            instance[ID], = struct.unpack('>I', node[ID])
        if instance.get(ID) != (index if index in (2, 3, 4, 6) else None) or instance['clock-div'] != 5:
            raise ValueError('unexpected firmware bank or divider')
        checker.validate(instance)
        paths.add(path)
    if len(paths) != 7:
        raise ValueError('duplicate controller aliases')
    count = 0
    for soc in (SOC, 'mediatek,mt6577-i2c'):
        for divider in (0, 1, 5, 8, 9, 16):
            for bank in (None, *range(8)):
                instance = {'compatible': [soc], 'clock-div': divider}
                if bank is not None:
                    instance[ID] = bank
                expected = (1 <= divider <= 8 and bank in (None, 2, 3, 4, 6)
                            if soc == SOC else bank is None)
                if checker.is_valid(instance) != expected:
                    raise ValueError('binding rejected or accepted an unexpected bus case')
                count += 1
    if checker.is_valid({'compatible': [SOC], 'clock-div': 5, 'mediatek,have-pmic': True}):
        raise ValueError('unexpected access through PMIC')
    print(f'PASS T78 binding subset: 7 dormant controllers, {count} divider/ID cases, no PMIC side')


if __name__ == '__main__':
    main()
