#pragma once

#include <stdint.h>
#include <string>
#include <vector>

bool decode_spi_binary(const std::vector<uint8_t>& data, std::string& xml);
