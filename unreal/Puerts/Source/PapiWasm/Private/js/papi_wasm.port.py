# Tencent is pleased to support the open source community by making Puerts available.
# Copyright (C) 2020 Tencent.  All rights reserved.
# Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may
# be subject to their corresponding license terms. This file is subject to the terms and conditions defined in file 'LICENSE',
# which is part of this source code package.

# No-library Emscripten port watched by WasmToolChain.cs so edits to Private/js/papi_wasm.js automatically trigger relinking.

def get(ports, settings, shared):
    return []


def clear(ports, settings, shared):
    pass


def show():
    return 'papi_wasm: PuerTS host JavaScript pesapi library (no native archive)'
