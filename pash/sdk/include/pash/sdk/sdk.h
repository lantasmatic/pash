/**
 * @file sdk.h
 * @brief Everything a plugin needs, in one include.
 */

#pragma once

/**
 * @defgroup sdk_api Plugin SDK
 * @brief Start with Plugin and Command. Describe inputs with ArgSpec and borrow Context for one invocation.
 * @see pash::sdk
 */

#include "pash/sdk/Access.h"
#include "pash/sdk/Arg.h"
#include "pash/sdk/ArgSpec.h"
#include "pash/sdk/Arguments.h"
#include "pash/sdk/Command.h"
#include "pash/sdk/Context.h"
#include "pash/sdk/Error.h"
#include "pash/sdk/ExitCode.h"
#include "pash/sdk/Handshake.h"
#include "pash/sdk/Plugin.h"
#include "pash/sdk/Profile.h"
#include "pash/sdk/Services.h"
#include "pash/sdk/Session.h"
#include "pash/sdk/Settings.h"
#include "pash/sdk/SimpleCommand.h"
#include "pash/sdk/Ui.h"
#include "pash/sdk/Version.h"

// re-export other modules for convenience

#include <pash/algo/algo.h>
#include <pash/console/console.h>
#include <pash/core/core.h>
