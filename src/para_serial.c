/*
 * The source of the MQTT daemon interacting with Paradox EVO control panel
 * via their's PRT3 module.
 *
 * para_serial.c
 *
 *  Created on: Jan 5, 2022
 *      Author: Darau, blė
 *
 *  This file is a part of personal use utilities developed to be used
 *  on various Linux devices.
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */
#include <stdlib.h>
#include <errno.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/select.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>


#include "log.h"
#include "para_serial.h"
#include "endpoints.h"
#include "zmq_helpers.h"

static int fd;

void *serial_thread(void *);

pthread_t start_para_serial(char *device, void *context)
{
    fd = open(device, O_RDWR | O_NOCTTY | O_NDELAY);

    if (fd < 0) {
        log_error("SERIAL: Could not open device %s: %s\n", device, strerror(errno));
        return (pthread_t) NULL;
    }

    struct termios tio = {
		.c_cflag = PARA_SERIAL_SPEED | CS8 | CLOCAL | CREAD,
		.c_iflag = 0,
		.c_oflag = 0,
		.c_lflag = NOFLSH,
		.c_cc = {0},
	};

	tcflush(fd, TCIFLUSH);
	tcsetattr(fd, TCSANOW, &tio);

    // Start threads
    pthread_t thread;

    pthread_create(&thread, NULL, serial_thread, context);

    return thread;
}

void *serial_thread(void *context)
{
    __label__ EXIT_SERIAL_THREAD;
    // TODO: Create writing thread
    log_info("SERIAL: starting thread...\n");

    void *command_receiver = NULL;
    void *kill_subscriber = NULL;
    void *serial_publisher = NULL;
    void *exit_status = PARA_SERIAL_EXIT_OK;
    int empty_reads = 0;
    int rc;

    /******* Initialize sockets **********/
    if ((rc = z_start_endpoint(context, &command_receiver, ZMQ_PULL, EPT_SERIAL_WRITE)) != 0) {
        log_error("SERIAL: cannot start command receiver: %d, exiting.\n", rc);
        exit_status = PARA_SERIAL_EXIT_FAILURE;
        goto EXIT_SERIAL_THREAD;
    }

    // Lamely give time for ZMQ PUB somewhere to initialize.
    sleep(1);

    if ((rc = z_connect_endpoint(context, &serial_publisher, ZMQ_PUSH, EPT_SERIAL_READ)) != 0) {
        log_error("SERIAL: cannot start serial publisher: %d, exiting.\n", rc);
        exit_status = PARA_SERIAL_EXIT_FAILURE;
        goto EXIT_SERIAL_THREAD;
    }
    
    if ((rc = z_connect_endpoint(context, &kill_subscriber, ZMQ_SUB, EPT_KILL)) != 0) {
        log_error("SERIAL: cannot subscribe to kill endpoint: %d, exiting.\n", rc);
        exit_status = PARA_SERIAL_EXIT_FAILURE;
        goto EXIT_SERIAL_THREAD;
    }//*/

    zmq_setsockopt(kill_subscriber, ZMQ_SUBSCRIBE, "", 0);
    /******* END of Initialize sockets **********/

    char buffer[PARA_SERIAL_BUFF_LEN];
    memset(buffer, 0, PARA_SERIAL_BUFF_LEN);

    char serial_input[PARA_SERIAL_INPUT_LEN];
    memset(serial_input, 0, PARA_SERIAL_INPUT_LEN);
    int input_pos = 0;
    int resync_mode = 0;  // 0 = normal mode, 1 = resync mode (flush to next \r)

    zmq_pollitem_t items[] = {
        { kill_subscriber, 0, ZMQ_POLLIN, 0 },
        { NULL, fd, ZMQ_POLLIN | ZMQ_POLLERR, 0 },
        { command_receiver, 0, ZMQ_POLLIN, 0 },
    };

    log_info("SERIAL: thread ready!\n");

    while(1) {
        zmq_poll(items, 3, -1);

        if (items[0].revents & ZMQ_POLLIN) {
            z_drop_message(kill_subscriber);
            log_info("SERIAL: received KILL, exitting\n");
            break;
        } else if (items[1].revents & ZMQ_POLLERR) {
            // POLLERR/POLLHUP: the device was unplugged or hung up. It will
            // not come back on this descriptor, so stop the daemon and let
            // the service manager restart it.
            log_error("SERIAL: device error or hang-up (PRT3 disconnected?), exiting.\n");
            exit_status = PARA_SERIAL_EXIT_FAILURE;
            break;
        } else if (items[1].revents & ZMQ_POLLIN) {
            // Bytes in serial to read?
            // ssize_t br = read(fd, &serial_input[input_pos], 1);
            ssize_t br = read(fd, buffer, PARA_SERIAL_BUFF_LEN);

            log_debug("SERIAL: buffer %ld [%s]\n", br, buffer);

            if (br > 0) {
                empty_reads = 0;

                for (int i = 0; i < br; i++) {
                    if (buffer[i] == PARA_SERIAL_EOL) {
                        // Found delimiter
                        if (resync_mode) {
                            // Exit resync mode, ready for next clean message
                            log_info("SERIAL: resync complete, ready for next message\n");
                            resync_mode = 0;
                            memset(serial_input, 0, PARA_SERIAL_INPUT_LEN);
                            input_pos = 0;
                        } else {
                            // Normal mode - send accumulated message
                            if (input_pos > 0) {
                                log_verbose("SERIAL: [%s]\n", serial_input);

                                zmq_msg_t message;
                                zmq_msg_init_size (&message, input_pos);
                                memcpy(zmq_msg_data(&message), serial_input, input_pos);
                                zmq_msg_send (&message, serial_publisher, 0);
                                zmq_msg_close (&message);
                            } else {
                                log_error("SERIAL: empty message detected, skipping send\n");
                            }

                            // Cleanup and read again
                            memset(serial_input, 0, PARA_SERIAL_INPUT_LEN);
                            input_pos = 0;
                        }
                    } else if (resync_mode) {
                        // In resync mode, discard all bytes until delimiter
                        continue;
                    } else if (buffer[i] != 0) {
                        // Normal mode - accumulate non-null bytes
                        serial_input[input_pos++] = buffer[i];

                        if (input_pos >= PARA_SERIAL_INPUT_LEN - 1) {
                            // Buffer overflow protection - enter resync mode
                            log_error("SERIAL: input buffer overflow! Entering resync mode. Buffer: [%s], Read: [%s]\n",
                                     serial_input, buffer);

                            resync_mode = 1;
                            memset(serial_input, 0, PARA_SERIAL_INPUT_LEN);
                            input_pos = 0;
                            // Don't break - continue processing to find delimiter
                        }
                    } else {
                        // Null byte encountered - enter resync mode
                        log_error("SERIAL: null byte detected at input_pos=%d, entering resync mode. Buffer: [%s]\n",
                                 input_pos, serial_input);

                        resync_mode = 1;
                        memset(serial_input, 0, PARA_SERIAL_INPUT_LEN);
                        input_pos = 0;
                        // Don't break - continue processing to find delimiter
                    }
                }

                memset(buffer, 0, PARA_SERIAL_BUFF_LEN);
            } else if (br == 0) {
                // A readable device that keeps returning no data has hung up.
                if (++empty_reads >= PARA_SERIAL_MAX_EMPTY_READS) {
                    log_error("SERIAL: device keeps returning no data (PRT3 disconnected?), exiting.\n");
                    exit_status = PARA_SERIAL_EXIT_FAILURE;
                    break;
                }
                log_verbose("SERIAL: nothing read!\n");
            } else if (errno != EAGAIN && errno != EINTR) {
                log_error("SERIAL: error reading from device: %s, exiting.\n", strerror(errno));
                exit_status = PARA_SERIAL_EXIT_FAILURE;
                break;
            }
        } else if (items[2].revents & ZMQ_POLLIN) {
            // log_info("SERIAL: receiving command to send to EVO...\n");
            zmq_msg_t message;
            
            zmq_msg_init (&message);
            int size = zmq_msg_recv (&message, command_receiver, 0);

            if (size > 0) {
                char *output = malloc(size + 1);
                
                memcpy (output, zmq_msg_data (&message), size);
                output[size] = 0;
                
                log_debug("SERIAL: sending the command out: %s...\n", output);
                output[size] = PARA_SERIAL_EOL;

                ssize_t wrc = write(fd, output, size + 1);
                
                if (wrc != size + 1) {
                    log_debug("\nSERIAL: wrote less bytes than expected: %ld!\n", wrc);
                }

                free(output);
                log_debug("done\n");
            }

            if (size >= 0) {
                zmq_msg_close (&message);
            }
        } else {
            log_info("SERIAL: POLLERR?..\n");
        }
    }//*/

EXIT_SERIAL_THREAD:
    if (command_receiver) {
        zmq_close(command_receiver);
    }
    
    if (serial_publisher) {
        zmq_close(serial_publisher);
    }

    if (kill_subscriber) {
        zmq_close(kill_subscriber);
    }

    close(fd);

    return exit_status;
}
