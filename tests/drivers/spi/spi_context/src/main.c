/*
 * Copyright The Zephyr Project Contributors
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Lock ownership of the SPI context that drivers share: spi_context_lock() and
 * spi_context_release() as a driver calls them around a transfer, with the
 * driver accepting or rejecting the configuration.
 */

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(spi_context_test);

#define DT_SPI_CTX_HAS_NO_CS_GPIOS 1
#include "spi_context.h"

#include <zephyr/ztest.h>

static struct {
	struct spi_context ctx;
} data = {
	SPI_CONTEXT_INIT_LOCK(data, ctx),
	SPI_CONTEXT_INIT_SYNC(data, ctx),
};

static const struct spi_config lock_cfg = {
	.operation = SPI_WORD_SET(8) | SPI_LOCK_ON,
};
static const struct spi_config other_lock_cfg = {
	.operation = SPI_WORD_SET(8) | SPI_LOCK_ON,
};
static const struct spi_config plain_cfg = {
	.operation = SPI_WORD_SET(8),
};

/* A synchronous transfer: the driver sets ctx->config only for a configuration it accepts. */
static void transfer(const struct spi_config *cfg, bool accepted, int status)
{
	spi_context_lock(&data.ctx, false, NULL, NULL, cfg);
	if (accepted) {
		data.ctx.config = cfg;
	}
	spi_context_release(&data.ctx, status);
}

static bool lock_taken(void)
{
	return k_sem_count_get(&data.ctx.lock) == 0;
}

static void before(void *fixture)
{
	ARG_UNUSED(fixture);

	data.ctx.config = NULL;
	spi_context_unlock_unconditionally(&data.ctx);
}

ZTEST(spi_context, test_lock_on_keeps_lock)
{
	transfer(&lock_cfg, true, 0);
	zassert_true(lock_taken(), "SPI_LOCK_ON transfer did not keep the lock");

	transfer(&lock_cfg, true, 0);
	zassert_true(lock_taken(), "second SPI_LOCK_ON transfer did not keep the lock");

	spi_context_unlock_unconditionally(&data.ctx);
	zassert_false(lock_taken(), "release did not free the lock");
}

ZTEST(spi_context, test_held_lock_kept_after_failure)
{
	transfer(&lock_cfg, true, 0);
	zassert_true(lock_taken(), "SPI_LOCK_ON transfer did not keep the lock");

	transfer(&lock_cfg, true, -EIO);
	zassert_true(lock_taken(), "failed transfer gave away a lock its caller held before");
}

ZTEST(spi_context, test_rejected_lock_on_config_releases)
{
	transfer(&lock_cfg, true, 0);
	spi_context_unlock_unconditionally(&data.ctx);

	/* ctx->config still points to the released SPI_LOCK_ON configuration */
	transfer(&other_lock_cfg, false, -EINVAL);
	zassert_false(lock_taken(), "rejected configuration kept a lock its caller never had");
}

ZTEST(spi_context, test_failed_transfer_after_accepted_config_keeps_lock)
{
	transfer(&lock_cfg, true, 0);
	spi_context_unlock_unconditionally(&data.ctx);

	transfer(&other_lock_cfg, true, -EIO);
	zassert_true(lock_taken(), "failed transfer gave away an SPI_LOCK_ON lock taken with it");
}

ZTEST(spi_context, test_rejected_plain_transfer_releases)
{
	transfer(&lock_cfg, true, 0);
	spi_context_unlock_unconditionally(&data.ctx);

	/* ctx->config still points to the released SPI_LOCK_ON configuration */
	transfer(&plain_cfg, false, -EINVAL);
	zassert_false(lock_taken(), "rejected transfer without SPI_LOCK_ON kept the lock");
}

ZTEST(spi_context, test_plain_transfer_releases)
{
	transfer(&plain_cfg, true, 0);
	zassert_false(lock_taken(), "transfer without SPI_LOCK_ON kept the lock");
}

ZTEST_SUITE(spi_context, NULL, NULL, before, NULL, NULL);
