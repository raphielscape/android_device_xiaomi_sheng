// SPDX-License-Identifier: Apache-2.0
// Link-time stand-in for liboplus_audiox.so, which has no DT_SONAME: linking
// against the prebuilt records its build path as DT_NEEDED. This library has
// the soname liboplus_audiox.so and the functions that the spatializer
// imports. It is never installed; the original library provides them.

#define STUB(name) void name(void) { __builtin_trap(); }

STUB(ncnn_model_close)
STUB(oplus_algo_audiox_set_dev)
STUB(oplus_algo_audiox_set_type)
STUB(oplus_algo_spat_create_init_obj)
STUB(oplus_algo_spat_get_aide_handle)
STUB(oplus_algo_spat_get_audiox_handle)
STUB(oplus_algo_spat_get_objsize)
STUB(oplus_algo_spat_get_version)
STUB(oplus_algo_spat_get_wsbufsize)
STUB(oplus_algo_spat_process)
STUB(oplus_algo_spat_reinit_obj)
STUB(oplus_algo_spat_roommodel_set)
STUB(oplus_algo_spat_set_paras)
STUB(oplus_algo_spat_update_obj)
