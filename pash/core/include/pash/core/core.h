/**
 * @file core.h
 * @brief Shared vault APIs. The shell includes VaultStore.h and FileLock.h separately.
 */

#pragma once

/**
 * @defgroup core_api Vault model and storage
 * @brief Use VaultPath and Vault for edits. The shell coordinates Transaction, FileLock and VaultStore.
 * @see pash::core
 */

#include "pash/core/Codec.h"
#include "pash/core/Error.h"
#include "pash/core/Files.h"
#include "pash/core/Legacy.h"
#include "pash/core/Names.h"
#include "pash/core/Node.h"
#include "pash/core/ThreeWayMerge.h"
#include "pash/core/Transaction.h"
#include "pash/core/Vault.h"
#include "pash/core/VaultHeader.h"
#include "pash/core/VaultPath.h"
