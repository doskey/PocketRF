set(FILPPER_LINUX_QUEUE_SPIN_US "20" CACHE STRING "Linux queue spin budget in microseconds (0 disables)")
if(NOT FILPPER_LINUX_QUEUE_SPIN_US MATCHES "^(0|[1-9][0-9]?)$")
    message(FATAL_ERROR "FILPPER_LINUX_QUEUE_SPIN_US must be an integer from 0 to 99")
endif()
set(LINUX_FURI ${CP0}/furi_linux)
set(CORE ${UP}/furi/core)
add_library(furi_linux STATIC
    ${LINUX_FURI}/thread.c ${LINUX_FURI}/sync.c ${LINUX_FURI}/timer.c ${LINUX_FURI}/queue.c
    ${CORE}/log.c ${CORE}/pubsub.c ${CORE}/record.c ${CORE}/string.c
    ${CORE}/event_loop.c ${CORE}/event_loop_tick.c ${CORE}/event_loop_timer.c
    ${CP0}/furi_override/check.c ${CP0}/furi_override/memmgr.c
    ${CP0}/print/printf_tiny.c ${CP0}/print/wrappers.c)
target_compile_definitions(furi_linux PUBLIC CP0_LINUX_FURI PRIVATE
    CP0_QUEUE_SPIN_US=${FILPPER_LINUX_QUEUE_SPIN_US})
target_include_directories(furi_linux BEFORE PRIVATE ${LINUX_FURI}/notify)
target_link_libraries(furi_linux PUBLIC filpper_options pthread)
