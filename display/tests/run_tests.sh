#!/bin/sh
# Host unit tests for the pure logic module (no LVGL / settings / ESP-IDF).
set -e
cc -std=c99 -Wall -Wextra -I../main -o logic_test logic_test.c ../main/logic.c -lm
./logic_test
