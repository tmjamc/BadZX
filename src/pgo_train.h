#ifndef PGO_TRAIN_H
#define PGO_TRAIN_H

// Hidden command-line option of BadZX.exe: BadZX.exe --pgo-train <list file> <base folder>
#define PGO_TRAIN_OPTION "--pgo-train"

// Runs the games, demos and tapes of a list without window, sound or UI, so that the instrumented build
// (x64-release-pgo-gen) writes its profile when it exits. Returns the exit code of the application.
int Pgo_train_run(const char* list_file, const char* base_folder);

#endif
