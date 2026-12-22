#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_log.h"
#include "mbedtls/version.h"

#if MBEDTLS_VERSION_MAJOR >= 4
#include "psa/crypto.h"
typedef psa_hash_operation_t lx_sha256_t;

static inline bool lx_sha256_start(lx_sha256_t *ctx)
{
    *ctx = psa_hash_operation_init();
    psa_status_t status = psa_crypto_init();
    if (status == PSA_SUCCESS) status = psa_hash_setup(ctx, PSA_ALG_SHA_256);
    if (status != PSA_SUCCESS) ESP_LOGE("lx_sha256", "start failed: %ld", (long)status);
    return status == PSA_SUCCESS;
}

static inline bool lx_sha256_update(lx_sha256_t *ctx, const void *data, size_t len)
{
    psa_status_t status = psa_hash_update(ctx, data, len);
    if (status != PSA_SUCCESS) ESP_LOGE("lx_sha256", "update failed: %ld", (long)status);
    return status == PSA_SUCCESS;
}

static inline bool lx_sha256_finish(lx_sha256_t *ctx, uint8_t hash[32])
{
    size_t len = 0;
    psa_status_t status = psa_hash_finish(ctx, hash, 32, &len);
    if (status != PSA_SUCCESS || len != 32)
        ESP_LOGE("lx_sha256", "finish failed: %ld, %u bytes", (long)status, (unsigned)len);
    return status == PSA_SUCCESS && len == 32;
}

static inline void lx_sha256_free(lx_sha256_t *ctx) { psa_hash_abort(ctx); }
#else
#include "mbedtls/sha256.h"
typedef mbedtls_sha256_context lx_sha256_t;

static inline bool lx_sha256_start(lx_sha256_t *ctx)
{
    mbedtls_sha256_init(ctx);
    int status = mbedtls_sha256_starts(ctx, 0);
    if (status) ESP_LOGE("lx_sha256", "start failed: %d", status);
    return status == 0;
}

static inline bool lx_sha256_update(lx_sha256_t *ctx, const void *data, size_t len)
{
    int status = mbedtls_sha256_update(ctx, data, len);
    if (status) ESP_LOGE("lx_sha256", "update failed: %d", status);
    return status == 0;
}

static inline bool lx_sha256_finish(lx_sha256_t *ctx, uint8_t hash[32])
{
    int status = mbedtls_sha256_finish(ctx, hash);
    if (status) ESP_LOGE("lx_sha256", "finish failed: %d", status);
    return status == 0;
}

static inline void lx_sha256_free(lx_sha256_t *ctx) { mbedtls_sha256_free(ctx); }
#endif
