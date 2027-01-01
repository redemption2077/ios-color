// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef PAGANI_S3910_H
#define PAGANI_S3910_H
#include <stddef.h>
#include <stdint.h>
#if defined(KERNEL) && !defined(HAKIOS_KCONFIG_H)
#include "../kconfig.h"
#endif
#ifdef __cplusplus
extern "C" {
#endif

#if defined(CONFIG_FAIRLADY_PHONE) && CONFIG_FAIRLADY_PHONE
#define S3910_SCAN_LAYOUT 1
#else
#define S3910_SCAN_LAYOUT 0
#endif
#define S3910_CONTACTS 10
#define S3910_PAYLOAD_MAX 512
/* One v1 header, count, at most six bytes per configured slot, padding.
 * The general Android HBP transfer is larger and uses a different bus driver. */
#define S3910_LBP_BYTES(slots) (4u + 1u + 6u * (slots) + 1u)
#define S3910_HBP_FRAME S3910_LBP_BYTES(S3910_CONTACTS)
struct s3910_contact {
    uint16_t x, y;
    uint8_t active;
#if S3910_SCAN_LAYOUT
    uint16_t raw_x, raw_y;
#endif
};
struct s3910_frame { struct s3910_contact contact[S3910_CONTACTS]; };
struct s3910_bus {
    void *context;
    int (*read)(void *, uint8_t *, size_t);
    int (*write)(void *, const uint8_t *, size_t);
    void (*sleep_ms)(void *, unsigned);
};
struct s3910 {
    struct s3910_bus bus;
    uint16_t max_x, max_y, config_size, max_write, max_read;
#if S3910_SCAN_LAYOUT
    uint8_t slots;
    uint8_t single_read;
    uint8_t wire[S3910_HBP_FRAME];
#endif
    uint8_t mode, code, ready, crc, version, sequence, extra_rc;
    uint16_t length;
    uint8_t command;
    const char *stage;
    uint32_t detail;
    uint8_t payload[S3910_PAYLOAD_MAX];
};
// The S3910 firmware remains on the controller; this path never erases or flashes it.
int s3910_start(struct s3910 *);
/* Only TOUCH has valid finger data. An unsolicited v1 report is never
 * a command ACK or evidence that the last finger has lifted. */
enum { S3910_OTHER = 0, S3910_TOUCH = 1, S3910_V1_AUX = 2 };
// Negative returns are protocol/transport failures.
int s3910_poll(struct s3910 *, struct s3910_frame *);
int s3910_decode(const uint8_t *, size_t, uint16_t, uint16_t, struct s3910_frame *);
void s3910_hid_report(const struct s3910_frame *, const struct s3910_frame *, uint8_t report[62]);
#ifdef __cplusplus
}
#endif
#endif
