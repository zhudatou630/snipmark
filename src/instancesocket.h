// SPDX-FileCopyrightText: 2026 Andy Stewart
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <string>


// The socket of the process that holds pins. Later launches hand it their
// capture so it can hide the pins first. Plain C++ on purpose: the client
// side runs before Qt starts, so forwarding costs no toolkit start-up.

// $XDG_RUNTIME_DIR/snipmark.sock, or empty without a runtime dir.
std::string instanceSocketPath();

// Asks the listening process for a capture and waits for it to accept.
// False means nobody took the request and the caller should capture itself.
bool forwardCaptureRequest(const std::string &path);

enum class ListenResult { Listening, AlreadyRunning, Failed };

// Binds path and locks path + ".lock", which the process keeps until it
// exits. A socket left by a dead process is replaced; one a live process
// still answers is left alone.
ListenResult listenForCaptureRequests(const std::string &path, int *fd,
                                      int *lock, std::string *error);

// Accepts every queued connection, acknowledges each capture request, and
// returns how many were acknowledged; a client that already gave up is not.
int takeCaptureRequests(int listener);
