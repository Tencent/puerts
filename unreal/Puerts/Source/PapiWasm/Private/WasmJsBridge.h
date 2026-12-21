/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may
 * be subject to their corresponding license terms. This file is subject to the terms and conditions defined in file 'LICENSE',
 * which is part of this source code package.
 */

#pragma once

#include "WasmPapiData.h"

EXTERN_C_START

// Main-thread JS library hooks (Private/js/papi_wasm.js) used only to spawn and terminate the dedicated JS Worker per env.
void papi_wasm_main_spawn_worker(int32_t env_id, void* ctx_ptr, void* channel_ptr);
void papi_wasm_main_terminate_worker(int32_t env_id);

EXTERN_C_END
