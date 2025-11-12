#include <err.h>
#include <libgen.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "logger.h"
#include "packet_capturer.h"

int main(int argc, char **argv)
{
    Logger::linkToDbNative("tamagent");
    SWSS_LOG_ENTER();

    SWSS_LOG_INFO("--- Starting tamagent ---");

    // Get TAM config
    Configuration config;
    PacketCapturer *packet_capturer = new MrvlModPacketCapturer(&config);
    if (!packet_capturer->startCapture())
    {
        SWSS_LOG_ERROR("Failed to start tamAgent");
        exit(EXIT_FAILURE);
    }

    return 0;
}

