// USB serial command line (115200 baud). Type "help" for commands.
#pragma once

namespace cli {
void poll();   // call from loop(): reads characters, runs a command per line
}
