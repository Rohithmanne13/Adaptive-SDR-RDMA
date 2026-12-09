/**
 * @file sdr_common.c
 * @brief Implementation of shared helpers (status-code strings).
 */
#include "sdr_common.h"

const char *sdr_status_str(int status)
{
    switch (status) {
    case SDR_OK:                return "OK";
    case SDR_ERR_INVALID_ARG:   return "INVALID_ARG";
    case SDR_ERR_NOMEM:         return "NOMEM";
    case SDR_ERR_BAD_MAGIC:     return "BAD_MAGIC";
    case SDR_ERR_BAD_VERSION:   return "BAD_VERSION";
    case SDR_ERR_HEADER_CRC:    return "HEADER_CRC";
    case SDR_ERR_PAYLOAD_CRC:   return "PAYLOAD_CRC";
    case SDR_ERR_WRONG_MESSAGE: return "WRONG_MESSAGE";
    case SDR_ERR_OUT_OF_RANGE:  return "OUT_OF_RANGE";
    case SDR_ERR_BAD_LENGTH:    return "BAD_LENGTH";
    case SDR_ERR_INCOMPLETE:    return "INCOMPLETE";
    case SDR_ERR_MESSAGE_CRC:   return "MESSAGE_CRC";
    case SDR_ERR_UNRECOVERABLE: return "UNRECOVERABLE";
    case SDR_ERR_STALE:         return "STALE";
    case SDR_ERR_TABLE_FULL:    return "TABLE_FULL";
    case SDR_ERR_ALREADY_DONE:  return "ALREADY_DONE";
    default:                    return "UNKNOWN";
    }
}
