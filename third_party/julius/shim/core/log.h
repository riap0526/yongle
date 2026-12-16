/*
 * This project's stand-in for Julius's core/log.h, used only by Julius's src/core/zip.c (third_party/julius/README.md):
 * the decompressor's error messages are dropped; its callers report a failure themselves.
 */
#ifndef CORE_LOG_H
#define CORE_LOG_H

#define log_error(message, param_str, param_int) ((void)0)

#endif
