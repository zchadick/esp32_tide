// Where the JSON parsers get their memory. ArduinoJson allocates in small pools, which on the board
// would land in scarce internal RAM; the board sets an allocator that uses PSRAM instead. The tests
// and the simulator keep the default (malloc).
#pragma once

#include <ArduinoJson.h>

namespace tide {

void setJsonAllocator(ArduinoJson::Allocator* allocator);
ArduinoJson::Allocator* jsonAllocator();

}  // namespace tide
