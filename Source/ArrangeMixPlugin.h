#pragma once

// Shared build header: the bus and model headers live under Source/.
#include "Common/SharedMemoryBus.h"
#include "Common/MixModels.h"

// --- Plugin identity -----------------------------------------------------
// Used when this target is built with JUCE's plugin wrapper, so the sources
// do not depend on the generated JucePlugin_Name macro.
namespace arrangemix
{
    constexpr auto kMasterPluginName    = "ArrangeMix Master";
    constexpr auto kSlavePluginName     = "ArrangeMix Slave";
    constexpr auto kManufacturerName    = "ArrangeMix";
    constexpr auto kManufacturerCode    = "ARMX";
    constexpr auto kCompanyWebsite      = "https://github.com/";

    constexpr auto kMasterPluginCode    = "ARMx";
    constexpr auto kSlavePluginCode     = "ARMs";

    constexpr auto kBundleIdBase        = "com.arrangemix.";

    constexpr auto kVersionString       = "1.0.0";
}
