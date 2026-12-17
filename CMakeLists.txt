cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(Janet)

target_sources(app
	PRIVATE
		src/main.c
		src/button.c
		src/led.c
		src/hall.c
		src/shock.c
		src/temp.c
		src/akku.c
		src/gps.c
		src/flash.c
		src/time.c
		src/sms.c
)
