/**
 * @file algo.h
 * @brief Public cryptography, secure memory and password generation APIs.
 */

#pragma once

/**
 * @defgroup algo_api Secret storage and password generation
 * @brief Use SecureString for passwords. Views borrow storage and must never outlive their owner.
 * @see pash::algo
 */

#include "pash/algo/Aead.h"
#include "pash/algo/Hash.h"
#include "pash/algo/Kdf.h"
#include "pash/algo/Key.h"
#include "pash/algo/Password.h"
#include "pash/algo/Random.h"
#include "pash/algo/SecureBuffer.h"
#include "pash/algo/SecureString.h"
#include "pash/algo/Wipe.h"
