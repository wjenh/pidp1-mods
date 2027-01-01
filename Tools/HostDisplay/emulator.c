// Replacements for the parts of the emulator that files compiled for Linux call.

#include <stddef.h>

#include "configuration.h"

static Configuration configuration;

// Returns a configuration with nothing set.
ConfigurationP
getConfiguration(void)
{
    return(&configuration);
}

// Returns NULL, no setting is ever found, so each one has its default.
ConfigurationSettingP
findConfigurationSetting(ConfigurationP configP, char *nameP)
{
    (void)configP;
    (void)nameP;
    return(NULL);
}
