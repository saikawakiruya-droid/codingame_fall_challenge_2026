#!/bin/sh
# Builds the simulator with g++ on Linux / WSL.
#   sh simulator/build.sh                  -> build/sim
#   sh simulator/build.sh tests            -> build/engine_tests
#   sh simulator/build.sh ../bot.cpp OUT   -> builds a bot
set -e
cd "$(dirname "$0")"
mkdir -p build
if [ "$1" = "tests" ]; then
    g++ -O2 -std=c++17 -Wall -o build/engine_tests tests/engine_tests.cpp src/engine.cpp
elif [ -n "$1" ]; then
    g++ -O2 -std=c++17 -o "${2:-build/bot}" "$1"
else
    g++ -O2 -std=c++17 -Wall -pthread -o build/sim src/engine.cpp src/process.cpp src/cglog.cpp src/main.cpp
fi
