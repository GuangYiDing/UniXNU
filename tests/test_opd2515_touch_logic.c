/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Host C11 ASan/UBSan unit tests for Opd2515TouchLogic.h (same-source header). */

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../package/UniXNUPkg/Library/UniXNULib/Opd2515TouchLogic.h"

static void put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8U) & 0xFFU);
}

static void put_le32(uint8_t *p, uint32_t v) {
    put_le16(p, (uint16_t)(v & 0xFFFFU));
    put_le16(p + 2U, (uint16_t)((v >> 16U) & 0xFFFFU));
}

static void write_csum16_le(uint8_t *buf, size_t len) {
    uint32_t sum = 0U;
    for (size_t i = 0U; i < len - 2U; i++) {
        sum += buf[i];
    }
    put_le16(buf + len - 2U, (uint16_t)(sum & 0xFFFFU));
}

static void test_checksum_and_tlmm(void) {
    uint8_t buf[16] = { 0x80, 0x01, 0x02, 0x03, 0x10, 0x20, 0x14, 0x0c, 0, 0, 0, 0, 0, 0, 0, 0 };
    write_csum16_le(buf, 14U);
    assert(opd_touch_checksum16_le_valid(buf, 14U) == 1);
    buf[3] ^= 0x01U;
    assert(opd_touch_checksum16_le_valid(buf, 14U) == 0);
    assert(opd_touch_checksum16_le_valid(buf, 2U) == 0);
    assert(opd_touch_checksum16_le_valid(NULL, 14U) == 0);

    // EGPIO_PRESENT (bit 11) forces EGPIO_ENABLE (bit 12)
    assert(opd_touch_tlmm_claim_cfg(0x00000800U, 0x00000280U) == 0x00001280U);
    assert(opd_touch_tlmm_claim_cfg(0x00000000U, 0x00000280U) == 0x00000280U);
}

static void test_cmd_db_parser(void) {
    uint8_t db[512];
    memset(db, 0, sizeof(db));
    put_le32(db + 0U, 1U);
    put_le32(db + 4U, OPD_TOUCH_CMD_DB_MAGIC);

    // Slave 0: VRM (sid=3), offset=0 from 144, count=3
    put_le16(db + 8U + 0U, 3U);
    put_le16(db + 8U + 2U, 0U);
    put_le16(db + 8U + 6U, 3U);

    // Entry 0: L4B_E0 -> 0x40700
    memcpy(db + 144U + 0U, "L4B_E0", 6U);
    put_le32(db + 144U + 16U, 0x40700U);
    // Entry 1: L9B_E0 -> 0x41400
    memcpy(db + 144U + 24U, "L9B_E0", 6U);
    put_le32(db + 144U + 24U + 16U, 0x41400U);
    // Entry 2: exact 8-char name "lnbbclk4" -> 0x50100 (no NUL terminator in id[8])
    memcpy(db + 144U + 48U, "lnbbclk4", 8U);
    put_le32(db + 144U + 48U + 16U, 0x50100U);

    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "L4B_E0") == 0x40700U);
    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "L9B_E0") == 0x41400U);
    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "lnbbclk4") == 0x50100U);
    // 9-char name, prefix mismatch, and empty string must all fail closed
    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "lnbbclk4x") == 0U);
    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "L4B_E") == 0U);
    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "") == 0U);
    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "NOPE") == 0U);

    // Out-of-bounds entry count (>512 or past db_len) fails closed
    put_le16(db + 8U + 6U, 600U);
    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "L4B_E0") == 0U);
    put_le16(db + 8U + 6U, 3U);

    // Bad magic must fail closed
    put_le32(db + 4U, 0xDEADBEEFU);
    assert(opd_touch_parse_cmd_db_addr(db, sizeof(db), "L4B_E0") == 0U);
    // Truncated buffer must fail closed
    assert(opd_touch_parse_cmd_db_addr(db, 64U, "L4B_E0") == 0U);
}

static void test_ic_info_parser(void) {
    uint8_t buf[128];
    memset(buf, 0, sizeof(buf));
    // 32B fixed + 5 tables of cnt=0 (5B) + 52B misc + 2B csum = 91B
    const uint16_t total = 91U;
    put_le16(buf + 0U, total);
    put_le32(buf + 6U, 0x12345678U);
    buf[28U] = 32U; // drv_num
    buf[29U] = 48U; // sen_num
    // 5 empty variable tables at offsets 32..36
    const size_t misc_off = 37U;
    put_le32(buf + misc_off + 0U, 0x10174U);  // cmd_addr
    put_le32(buf + misc_off + 24U, 0x1036CU); // frame_data_addr
    put_le32(buf + misc_off + 44U, 0x10274U); // touch_data_addr
    put_le16(buf + misc_off + 48U, 8U);
    put_le16(buf + misc_off + 50U, 8U);
    write_csum16_le(buf, total);

    OPD_TOUCH_IC_INFO info;
    memset(&info, 0, sizeof(info));
    assert(opd_touch_parse_ic_info(buf, sizeof(buf), &info) == 1);
    assert(info.config_id == 0x12345678U);
    assert(info.drv_num == 32U && info.sen_num == 48U);
    assert(info.cmd_addr == 0x10174U);
    assert(info.frame_data_addr == 0x1036CU);
    assert(info.touch_data_addr == 0x10274U);

    // Corrupt checksum fails closed
    buf[28U] = 33U;
    assert(opd_touch_parse_ic_info(buf, sizeof(buf), &info) == 0);

    // Non-empty variable tables (cnt=2 in table 0 -> +4B) valid at total=95
    memset(buf, 0, sizeof(buf));
    put_le16(buf + 0U, 95U);
    buf[28U] = 32U;
    buf[29U] = 48U;
    buf[32U] = 2U; // 2 * 2B entries in table 0
    const size_t misc2 = 41U;
    put_le32(buf + misc2 + 24U, 0x1036CU);
    put_le32(buf + misc2 + 44U, 0x10274U);
    write_csum16_le(buf, 95U);
    assert(opd_touch_parse_ic_info(buf, sizeof(buf), &info) == 1);

    // Tail boundary: 52B left (no room for 2B checksum after misc) must fail closed!
    memset(buf, 0, sizeof(buf));
    put_le16(buf + 0U, 89U); // 37 + 52 = 89 (would alias checksum into point_struct_len)
    buf[28U] = 32U;
    buf[29U] = 48U;
    put_le32(buf + 37U + 24U, 0x1036CU);
    put_le32(buf + 37U + 44U, 0x10274U);
    write_csum16_le(buf, 89U);
    assert(opd_touch_parse_ic_info(buf, sizeof(buf), &info) == 0);

    // Zero frame_data_addr or touch_data_addr fails closed
    memset(buf, 0, sizeof(buf));
    put_le16(buf + 0U, 91U);
    put_le32(buf + 37U + 24U, 0U);
    put_le32(buf + 37U + 44U, 0x10274U);
    write_csum16_le(buf, 91U);
    assert(opd_touch_parse_ic_info(buf, sizeof(buf), &info) == 0);
}

static void test_hbp_header_parser(void) {
    uint8_t hdr[16];
    uint8_t proto = OPD_TOUCH_HBP_PROTO_AUTO;
    OPD_TOUCH_HBP_HDR out;

    // Legacy 14B valid header
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 0x80U;
    hdr[1] = 0x01U;
    put_le16(hdr + 4U, 0x0042U);
    put_le16(hdr + 6U, OPD_TOUCH_FRAME_LEN);
    write_csum16_le(hdr, 14U);
    opd_touch_parse_hbp_header(hdr, &proto, OPD_TOUCH_MAX_FRAME_LEN, &out);
    assert(out.status == OPD_TOUCH_HBP_OK);
    assert(proto == OPD_TOUCH_HBP_PROTO_LEGACY14);
    assert(out.frame_len == OPD_TOUCH_FRAME_LEN);
    assert(out.has_reset == 0U);

    // Reset flag allowed with frameLen=0
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 0x80U;
    hdr[9] = 0x80U;
    write_csum16_le(hdr, 14U);
    opd_touch_parse_hbp_header(hdr, &proto, OPD_TOUCH_MAX_FRAME_LEN, &out);
    assert(out.status == OPD_TOUCH_HBP_OK);
    assert(out.has_reset == 1U);

    // New 16B header auto-lock
    proto = OPD_TOUCH_HBP_PROTO_AUTO;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 0x80U;
    hdr[1] = 0x02U;
    put_le16(hdr + 3U, OPD_TOUCH_FRAME_LEN);
    write_csum16_le(hdr, 16U);
    opd_touch_parse_hbp_header(hdr, &proto, OPD_TOUCH_MAX_FRAME_LEN, &out);
    assert(out.status == OPD_TOUCH_HBP_OK);
    assert(proto == OPD_TOUCH_HBP_PROTO_NEW16);

    // Not ready
    hdr[0] = 0x00U;
    opd_touch_parse_hbp_header(hdr, &proto, OPD_TOUCH_MAX_FRAME_LEN, &out);
    assert(out.status == OPD_TOUCH_HBP_NOT_READY);

    // NEW16 reset flag allowed with frameLen=0 + NULL out / locked_proto safety
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 0x80U;
    hdr[7] = 0x01U;
    write_csum16_le(hdr, 16U);
    opd_touch_parse_hbp_header(hdr, &proto, OPD_TOUCH_MAX_FRAME_LEN, &out);
    assert(out.status == OPD_TOUCH_HBP_OK && out.has_reset == 1U);
    opd_touch_parse_hbp_header(hdr, NULL, OPD_TOUCH_MAX_FRAME_LEN, &out);
    assert(out.status == OPD_TOUCH_HBP_OK);
    opd_touch_parse_hbp_header(hdr, &proto, OPD_TOUCH_MAX_FRAME_LEN, NULL);

    // BAD_LEN preserves AUTO and BAD_CSUM fails closed
    proto = OPD_TOUCH_HBP_PROTO_AUTO;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 0x80U;
    put_le16(hdr + 6U, 5000U); // > OPD_TOUCH_MAX_FRAME_LEN
    write_csum16_le(hdr, 14U);
    opd_touch_parse_hbp_header(hdr, &proto, OPD_TOUCH_MAX_FRAME_LEN, &out);
    assert(out.status == OPD_TOUCH_HBP_BAD_LEN && proto == OPD_TOUCH_HBP_PROTO_AUTO);
    hdr[13] ^= 0xFFU;
    opd_touch_parse_hbp_header(hdr, &proto, OPD_TOUCH_MAX_FRAME_LEN, &out);
    assert(out.status == OPD_TOUCH_HBP_BAD_CSUM);
}

static void fill_matrix(uint8_t *mat, uint16_t base_val, int32_t row_cmr, int32_t col_cmr,
                        int finger_r, int finger_c, int32_t finger_dip) {
    for (uint32_t r = 0U; r < OPD_TOUCH_ROWS; r++) {
        for (uint32_t c = 0U; c < OPD_TOUCH_COLS; c++) {
            int32_t v = (int32_t)base_val;
            if ((r & 1U) == 0U) v += row_cmr; else v -= row_cmr;
            if ((c & 1U) == 0U) v += col_cmr; else v -= col_cmr;
            if (finger_r >= 0 && finger_c >= 0) {
                int dr = (int)r - finger_r;
                int dc = (int)c - finger_c;
                int d2 = dr * dr + dc * dc;
                if (d2 == 0) v -= finger_dip;
                else if (d2 == 1) v -= (finger_dip * 2) / 3;
                else if (d2 == 2) v -= finger_dip / 3;
            }
            if (v < 0) v = 0;
            put_le16(mat + (r * OPD_TOUCH_COLS + c) * 2U, (uint16_t)v);
        }
    }
}

static void test_hbp_tracker_and_cmr(void) {
    OPD_TOUCH_TRACKER tr;
    OPD_TOUCH_POINT pt;
    uint8_t mat[OPD_TOUCH_TAXELS * 2U];

    opd_touch_tracker_reset(&tr);

    // NULL safety (Red->Green for NULL tr/mat/out before deref)
    opd_touch_hbp_process_frame(NULL, mat, &pt);
    assert(pt.calibrated == 0U && pt.down == 0U);
    opd_touch_hbp_process_frame(&tr, NULL, &pt);
    assert(pt.calibrated == 0U && pt.down == 0U);
    opd_touch_hbp_process_frame(&tr, mat, NULL);

    // Unwritten all-zero frame ignored
    memset(mat, 0, sizeof(mat));
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.calibrated == 0U && pt.down == 0U);
    assert(tr.frame_count == 0U);

    // Warmup + calibration frames
    fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
    for (uint32_t f = 0U; f < OPD_TOUCH_WARMUP_FRAMES + OPD_TOUCH_CAL_FRAMES; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
        assert(pt.calibrated == 0U);
    }
    assert(tr.base_ready == 1U);

    // Idle frame with massive +-280 OLED row+col common-mode noise -> CMR cancels it completely!
    fill_matrix(mat, 2000U, 280, 150, -1, -1, 0);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.calibrated == 1U && pt.down == 0U);

    // USB-C 16-row curved kLineShape interference COMBINED with +-120 OLED col_cmr
    // (must still match and cancel curved EMI, and must NOT poison base_fp over 150 idle frames!)
    {
        static const int32_t amp[16] = {
            240, -220, 260, -240, 210, -250, 230, -210,
            -260, 240, -230, 250, -220, 210, -240, 260
        };
        uint32_t prev_noisy = tr.noisy_blocks;
        int32_t  base_before = tr.base_fp[8U * OPD_TOUCH_COLS + 47U];
        fill_matrix(mat, 2000U, 0, 120, -1, -1, 0);
        for (uint32_t r = 0U; r < 16U; r++) {
            for (uint32_t c = 0U; c < OPD_TOUCH_COLS; c++) {
                int32_t v = (int32_t)opd_touch_le16(mat + (r * OPD_TOUCH_COLS + c) * 2U);
                v += (amp[r] * gOpdTouchLineShape[c]) / 1024;
                put_le16(mat + (r * OPD_TOUCH_COLS + c) * 2U, (uint16_t)v);
            }
        }
        // Sustain combined OLED col_cmr + USB-C curved EMI for 150 idle frames
        for (uint32_t f = 0U; f < 150U; f++) {
            opd_touch_hbp_process_frame(&tr, mat, &pt);
            assert(pt.calibrated == 1U && pt.down == 0U);
        }
        assert(tr.noisy_blocks >= prev_noisy + 150U);
        // Red->Green check: base_fp must NOT have absorbed raw curved EMI during shaped frames!
        assert(tr.base_fp[8U * OPD_TOUCH_COLS + 47U] == base_before);

        // Now EMI drops to 0 ONLY on adjacent same-sign rows 7 & 8 while all other rows
        // stay flat (changes < 2 -> shaped=0). With unpoisoned base_fp, zero phantom tap!
        fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
        for (uint32_t r = 7U; r <= 8U; r++) {
            for (uint32_t c = 0U; c < OPD_TOUCH_COLS; c++) {
                put_le16(mat + (r * OPD_TOUCH_COLS + c) * 2U, 2000U);
            }
        }
        opd_touch_hbp_process_frame(&tr, mat, &pt);
        assert(pt.calibrated == 1U && pt.down == 0U);
        assert(pt.peak < 20);

        // Full-panel 32-row bimodal curved EMI (17 negative rows, 15 positive rows including
        // two adjacent +240 rows): Pass 0a MUST cancel before column median snaps to -240*shape
        // and doubles the 15 positive rows into +480*shape!
        {
            static const int32_t amp32[32] = {
                -240,  240, -240,  240, -240, -240,  240,  240,
                -240,  240, -240,  240, -240,  240, -240, -240,
                -240,  240, -240,  240, -240,  240,  240, -240,
                -240,  240, -240,  240, -240,  240, -240,  240
            };
            fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
            for (uint32_t r = 0U; r < OPD_TOUCH_ROWS; r++) {
                for (uint32_t c = 0U; c < OPD_TOUCH_COLS; c++) {
                    int32_t v = 2000 + ((amp32[r] * gOpdTouchLineShape[c]) / 1024);
                    put_le16(mat + (r * OPD_TOUCH_COLS + c) * 2U, (uint16_t)v);
                }
            }
            opd_touch_hbp_process_frame(&tr, mat, &pt);
            assert(pt.calibrated == 1U && pt.down == 0U);
            assert(pt.peak < 20);
        }

        // Now place a realistic light BOE XN254 finger tap (dip=180) at (r=8, c=20)
        // ON TOP of combined OLED col_cmr=120 + massive USB-C curved EMI -> enters cleanly
        // in 2 frames with accurate coordinates!
        fill_matrix(mat, 2000U, 0, 120, 8, 20, 180);
        for (uint32_t r = 0U; r < 16U; r++) {
            for (uint32_t c = 0U; c < OPD_TOUCH_COLS; c++) {
                int32_t v = (int32_t)opd_touch_le16(mat + (r * OPD_TOUCH_COLS + c) * 2U);
                v += (amp[r] * gOpdTouchLineShape[c]) / 1024;
                put_le16(mat + (r * OPD_TOUCH_COLS + c) * 2U, (uint16_t)v);
            }
        }
        for (uint32_t f = 0U; f < OPD_TOUCH_ENTER_FRAMES; f++) {
            opd_touch_hbp_process_frame(&tr, mat, &pt);
        }
        assert(pt.calibrated == 1U && pt.down == 1U);
        // Expected: x ~= 8/31 * 1679 = 433, y ~= 20/47 * 2519 = 1072
        assert(pt.x >= 400U && pt.x <= 470U);
        assert(pt.y >= 1030U && pt.y <= 1115U);

        // Lift cleanly
        fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
        for (uint32_t f = 0U; f < OPD_TOUCH_RELEASE_FRAMES; f++) {
            opd_touch_hbp_process_frame(&tr, mat, &pt);
        }
        assert(pt.down == 0U);
    }

    // 1D single-row spike (row 14 seam) -> MUST be rejected even at 250 dip!
    fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
    for (uint32_t c = 18U; c <= 24U; c++) {
        put_le16(mat + (14U * OPD_TOUCH_COLS + c) * 2U, 1750U);
    }
    for (uint32_t f = 0U; f < 4U; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
        assert(pt.calibrated == 1U && pt.down == 0U);
    }

    // 1D single-column spike (col 20, 7 consecutive rows, col_nbr == 0) -> MUST be rejected!
    fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
    for (uint32_t r = 10U; r <= 16U; r++) {
        put_le16(mat + (r * OPD_TOUCH_COLS + 20U) * 2U, 1750U);
    }
    for (uint32_t f = 0U; f < 4U; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
        assert(pt.calibrated == 1U && pt.down == 0U);
    }

    // Spatial-jump reset of enter_streak: light borderline tap jumps >2 taxels between Frame 1 and Frame 2 -> stays up!
    fill_matrix(mat, 2000U, 0, 0, 10, 10, 145);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.down == 0U && tr.enter_streak == 1U);
    fill_matrix(mat, 2000U, 0, 0, 20, 35, 145);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.down == 0U && tr.enter_streak == 1U);
    fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(tr.enter_streak == 0U);

    // Real finger tap at center (r=15, c=23) with +-250 OLED common-mode noise
    fill_matrix(mat, 2000U, 250, 120, 15, 23, 250);
    for (uint32_t f = 0U; f < OPD_TOUCH_ENTER_FRAMES; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
    }
    assert(pt.calibrated == 1U && pt.down == 1U);
    // Expected: x ~= 15/31 * 1679 = 812, y ~= 23/47 * 2519 = 1232
    assert(pt.x >= 790U && pt.x <= 835U);
    assert(pt.y >= 1200U && pt.y <= 1265U);

    // Hysteresis hold: dip drops to 85 (between 70 and 120) -> stays down
    fill_matrix(mat, 2000U, 100, 50, 15, 23, 85);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.down == 1U);

    // Release debounce (OPD_TOUCH_RELEASE_FRAMES=2): 1-frame dip holds down, 2nd frame releases
    fill_matrix(mat, 2000U, 100, 50, 15, 23, 40);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.down == 1U);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.down == 0U);

    // Fast 1-frame tap: realistic BOE XN254 finger (dip=280, strong 2D neighbors) registers on Frame 1!
    fill_matrix(mat, 2000U, 0, 0, 10, 28, 280);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.down == 1U);
    fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
    for (uint32_t f = 0U; f < OPD_TOUCH_RELEASE_FRAMES; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
    }
    assert(pt.down == 0U);

    // Light borderline 2D tap (dip=145, nbr~70/96) requires 2 frames before entering
    fill_matrix(mat, 2000U, 0, 0, 12, 24, 145);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.down == 0U);
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.down == 1U);
    fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
    for (uint32_t f = 0U; f < OPD_TOUCH_RELEASE_FRAMES; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
    }
    assert(pt.down == 0U);

    // line_known time-advance invariance (via real quiet frames) & reset dirty-state cleanup
    {
        opd_u32 known = 0U;
        assert(opd_line_take_block(OPD_BLOCK_BOTH_WAYS, &known) == 0);
        assert(opd_line_take_block(OPD_BLOCK_SHAPE, &known) == 1);
        assert(known == OPD_LINE_KNOWN);
        assert(opd_line_take_block(OPD_BLOCK_BOTH_WAYS, &known) == 1);

        // Advance quiet frames through opd_touch_hbp_process_frame() to verify line_known decays to 0
        tr.line_known = 3U;
        fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
        for (uint32_t f = 0U; f < 3U; f++) {
            opd_touch_hbp_process_frame(&tr, mat, &pt);
        }
        assert(tr.line_known == 0U);
        assert(opd_line_take_block(OPD_BLOCK_BOTH_WAYS, &tr.line_known) == 0);

        OPD_TOUCH_TRACKER dirty = tr;
        dirty.line_known   = 500U;
        dirty.noisy_blocks = 42U;
        dirty.enter_streak = 2U;
        opd_touch_tracker_reset(&dirty);
        assert(dirty.line_known == 0U);
        assert(dirty.noisy_blocks == 0U);
        assert(dirty.enter_streak == 0U);
        assert(dirty.base_ready == 0U);
    }

    // Corners: top-left (0,0) and bottom-right (31,47)
    fill_matrix(mat, 2000U, 0, 0, 0, 0, 250);
    for (uint32_t f = 0U; f < OPD_TOUCH_ENTER_FRAMES; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
    }
    assert(pt.down == 1U && pt.x < 100U && pt.y < 100U);

    fill_matrix(mat, 2000U, 0, 0, -1, -1, 0);
    for (uint32_t f = 0U; f < OPD_TOUCH_RELEASE_FRAMES; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
    }
    assert(pt.down == 0U);

    fill_matrix(mat, 2000U, 0, 0, 31, 47, 250);
    for (uint32_t f = 0U; f < OPD_TOUCH_ENTER_FRAMES; f++) {
        opd_touch_hbp_process_frame(&tr, mat, &pt);
    }
    assert(pt.down == 1U && pt.x > 1580U && pt.y > 2420U);

    // Whole-screen transient noise burst (>384 scattered taxels) -> rejected safely
    for (uint32_t r = 0U; r < OPD_TOUCH_ROWS; r++) {
        for (uint32_t c = 0U; c < OPD_TOUCH_COLS; c++) {
            uint16_t v = (((r + c) % 3U) == 0U) ? 1600U : 2000U;
            put_le16(mat + (r * OPD_TOUCH_COLS + c) * 2U, v);
        }
    }
    opd_touch_hbp_process_frame(&tr, mat, &pt);
    assert(pt.calibrated == 1U && pt.down == 0U);
}

int main(void) {
    test_checksum_and_tlmm();
    test_cmd_db_parser();
    test_ic_info_parser();
    test_hbp_header_parser();
    test_hbp_tracker_and_cmr();
    printf("PASS: test_opd2515_touch_logic (all assertions green)\n");
    return 0;
}
