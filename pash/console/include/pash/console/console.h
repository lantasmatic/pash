/**
 * @file console.h
 * @brief Public terminal input, editing and rendering APIs.
 */

#pragma once

/**
 * @defgroup console_api Terminal input and output
 * @brief Use Console for streams, LineEditor for commands and SecretSink for password input.
 * @see pash::console
 */

#include "pash/console/ConsoleIO.h"
#include "pash/console/Error.h"
#include "pash/console/History.h"
#include "pash/console/Key.h"
#include "pash/console/KeyDecoder.h"
#include "pash/console/LineEditor.h"
#include "pash/console/ListView.h"
#include "pash/console/Progress.h"
#include "pash/console/Prompt.h"
#include "pash/console/Prompts.h"
#include "pash/console/Secret.h"
#include "pash/console/Style.h"
#include "pash/console/Table.h"
#include "pash/console/Terminal.h"
#include "pash/console/Text.h"
