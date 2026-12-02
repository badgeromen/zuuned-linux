/*
 * zmdb.h — limits shared by the ZMDB transport (zmdb_io.c), the ZMDB parser
 * (zmdb.c) and the PTP layer's GetZMDB wait (ptp.c).
 *
 * Part of libzune.
 */

#ifndef ZUNE_ZMDB_H
#define ZUNE_ZMDB_H

/* Largest GetZMDB response accepted, its 12-byte header included. */
#define ZMDB_MAX_TOTAL (64u * 1024u * 1024u)

/* Most entries one media descriptor may list. Every real item costs at least
 * 16 bytes of the database (its 4-byte descriptor entry, its 8-byte index
 * entry and its record's 4-byte header), so a descriptor listing more cannot
 * describe a real library: the scan fails instead of allocating for it. */
#define ZMDB_MAX_ENTRIES (ZMDB_MAX_TOTAL / 16u)

/* How long a busy device may take to start sending the database (a Classic
 * hard drive, or any Zune right after a large sync builds it first). */
#define ZMDB_HEADER_WAIT_MS 60000u

#endif /* ZUNE_ZMDB_H */
