#!/usr/bin/env bash

# TODO: support dynamic breakout
export PORT_SPEED_MODE=$(sonic-cfggen -d -v "DEVICE_METADATA['localhost']['port_speed_mode']")

exec /usr/bin/tamagent
