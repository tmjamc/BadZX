#ifndef MD5_H
#define MD5_H

#include <stddef.h>
#include <stdint.h>

#define MD5_LENGTH 16

// RFC 1321. Only to recognise files: it isn't safe for anything else
void Md5_calculate(const uint8_t* data, size_t length, uint8_t md5[MD5_LENGTH]);

#endif
