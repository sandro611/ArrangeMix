#pragma once

// Standalone build: the shared bus and model headers live under Source/.
#include "Common/SharedMemoryBus.h"
#include "Common/MixModels.h"

// --- Plugin identity -----------------------------------------------------
// Only used when this target is built with JUCE's plugin wrapper
// (JucePlugin_Build_Standalone == 0). Nothing else in the code needs changing.
namespace arrangemix
{
    constexpr auto kMasterPluginName    = "PlasticGen Master";
    constexpr auto kSlavePluginName     = "PlasticGen Slave";
    constexpr auto kManufacturerName    = "PlasticGen";
    constexpr auto kManufacturerCode    = "ARMX";
    constexpr auto kCompanyWebsite      = "https://github.com/";

    constexpr auto kMasterPluginCode    = "ARMx";
    constexpr auto kSlavePluginCode     = "ARMs";

    constexpr auto kBundleIdBase        = "com.plasticgen.";

    constexpr auto kVersionString       = "1.0.0";
}
