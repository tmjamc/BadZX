#ifndef DEBUG_SERVER_H
#define DEBUG_SERVER_H

#include <stdbool.h>

// Lets DeZog, the Z80 debugger of VS Code, control the emulation: BadZX waits for its connection in a port of this computer, and speaks DZRP
// (the DeZog Remote Protocol, version 2.2: https://github.com/maziac/DeZog/blob/main/design/DeZogProtocol.md)

// Hidden command-line option, for now: BadZX --dezog, or BadZX --dezog 14000 to choose the port
#define DEBUG_SERVER_OPTION "--dezog"

extern bool Debug_server_connected;

// Before the emulation thread starts. 0 for the default port
void Debug_server_set_port(int port);

// The rest, from the emulation thread. Without Debug_server_set_port they do nothing
bool Debug_server_init(void); // Returns false if the port can't be used
void Debug_server_clean_up(void);
void Debug_server_update(void); // Between two frames: answers what has come, and tells when the emulation stops

#endif
