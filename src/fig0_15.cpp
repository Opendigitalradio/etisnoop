/*
    Copyright (C) 2026 Opendigitalradio

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "figs.hpp"
#include <algorithm>

static const char *fig0_15_phase_name(uint8_t phase)
{
    switch (phase) {
        case 0: return "Pre-trigger";
        case 1: return "Trigger";
        case 2: return "Sustain";
        case 3: return "End";
        default: return "Unknown";
    }
}

static const char *fig0_15_stage_name(uint8_t stage)
{
    switch (stage) {
        case 0: return "Level 1 Start";
        case 1: return "Level 1 Update";
        case 2: return "Level 1 Repeat";
        case 3: return "Level 1 Critical";
        case 4: return "Level 2 Start";
        case 5: return "Level 2 Update";
        case 6: return "Level 2 Repeat";
        case 7: return "Test";
        default: return "Unknown";
    }
}

struct fig0_15_bounds_t {
    double south;
    double north;
    double west;
    double east;
};

static double fig0_15_longitude(double easterly_extent, bool east_edge)
{
    if (easterly_extent > 180 or (easterly_extent == 180 and not east_edge)) {
        return easterly_extent - 360;
    }
    return easterly_extent;
}

static void fig0_15_subdivide(fig0_15_bounds_t& bounds, uint8_t digit)
{
    const double latitude_step = (bounds.north - bounds.south) / 4;
    const double longitude_step = (bounds.east - bounds.west) / 4;
    const uint8_t row = digit >> 2;
    const uint8_t column = digit & 0x03;
    const double old_north = bounds.north;
    const double old_west = bounds.west;

    bounds.north = old_north - row * latitude_step;
    bounds.south = old_north - (row + 1) * latitude_step;
    bounds.west = old_west + column * longitude_step;
    bounds.east = old_west + (column + 1) * longitude_step;
}

static bool fig0_15_get_location_bounds(
        uint8_t zone,
        const std::vector<uint8_t>& digits,
        bool subcodes_present,
        fig0_15_bounds_t& bounds,
        bool& polar_zone_envelope)
{
    if (zone > 41 or digits.empty()) {
        return false;
    }

    polar_zone_envelope = false;
    size_t first_subdivision = 0;
    if (zone == 0 or zone == 41) {
        const uint8_t first_digit = digits[0];
        if (first_digit == 0) {
            if (digits.size() != 1 or subcodes_present) {
                return false;
            }
            bounds.south = zone == 0 ? 72 : -90;
            bounds.north = zone == 0 ? 90 : -72;
            bounds.west = -180;
            bounds.east = 180;
            polar_zone_envelope = true;
            return true;
        }

        double easterly_extent_start;
        double longitude_width;
        if (first_digit <= 10) {
            bounds.south = zone == 0 ? 72 : -81;
            bounds.north = zone == 0 ? 81 : -72;
            easterly_extent_start = (first_digit - 1) * 36;
            longitude_width = 36;
        }
        else {
            bounds.south = zone == 0 ? 81 : -90;
            bounds.north = zone == 0 ? 90 : -81;
            easterly_extent_start = (first_digit - 11) * 72;
            longitude_width = 72;
        }
        bounds.west = fig0_15_longitude(easterly_extent_start, false);
        bounds.east = fig0_15_longitude(
                easterly_extent_start + longitude_width, true);
        first_subdivision = 1;
    }
    else {
        const uint8_t row = (zone - 1) / 10;
        const uint8_t column = (zone - 1) % 10;
        bounds.north = 72 - 36 * row;
        bounds.south = bounds.north - 36;
        bounds.west = fig0_15_longitude(36 * column, false);
        bounds.east = fig0_15_longitude(36 * (column + 1), true);
    }

    for (size_t digit = first_subdivision; digit < digits.size(); digit++) {
        fig0_15_subdivide(bounds, digits[digit]);
    }
    return true;
}

static std::string fig0_15_format_bounds(const fig0_15_bounds_t& bounds)
{
    return strprintf("Latitude=[%.5f, %.5f], Longitude=[%.5f, %.5f]",
            bounds.south, bounds.north, bounds.west, bounds.east);
}

// FIG 0/15 EWS information, ETSI TS 104 089 Annex E.
fig_result_t fig0_15(fig0_common_t& fig0, const display_settings_t &disp)
{
    fig_result_t r;
    const uint8_t *f = fig0.f;
    const size_t figlen = fig0.figlen;

    if (figlen < 1) {
        r.errors.push_back("FIG 0/15 is missing its header");
        return r;
    }

    r.msgs.emplace_back("Alarm Support Announcement (EWS)");

    const bool cn = (f[0] & 0x80) != 0;
    const bool oe = (f[0] & 0x40) != 0;
    const bool discard = (f[0] & 0x20) != 0;
    r.msgs.emplace_back(1, strprintf("P/D flag=%u (%s)",
            discard, discard ? "Discard" : "Process"));

    if (figlen == 1) {
        if (not cn or oe) {
            r.errors.push_back("Heartbeat form requires C/N=1 and OE=0");
        }
        r.msgs.emplace_back(1, "Heartbeat (no active alert)");
        return r;
    }

    size_t i = 1;
    uint8_t phase = 1;

    if (oe) {
        if (figlen - i < 2) {
            r.errors.push_back("FIG 0/15 is missing the other ensemble EId");
            return r;
        }
        const uint16_t eid = (static_cast<uint16_t>(f[i]) << 8) | f[i + 1];
        i += 2;
        r.msgs.emplace_back(1, strprintf("Other ensemble EId=0x%04X", eid));
        r.msgs.emplace_back(1, "Phase=Trigger (other ensemble)");
    }
    else {
        phase = f[i] >> 6;
        const uint8_t subchid = f[i] & 0x3F;
        i++;
        r.msgs.emplace_back(1, strprintf("Phase=%s",
                    fig0_15_phase_name(phase)));
        r.msgs.emplace_back(1, strprintf("SubChId=%u", subchid));

        if (phase == 0) {
            if (figlen - i < 1) {
                r.errors.push_back("Pre-trigger FIG 0/15 is missing the Sec field");
                return r;
            }
            const uint8_t rfa = f[i] >> 6;
            const uint8_t sec = f[i] & 0x3F;
            i++;
            if (rfa != 0) {
                r.errors.push_back(strprintf("Rfa=%u invalid value", rfa));
            }
            r.msgs.emplace_back(1, strprintf("Sec=%u", sec));
        }
    }

    if (phase <= 1) {
        if (figlen - i < 1) {
            r.errors.push_back("FIG 0/15 is missing the Status field");
            return r;
        }

        const uint8_t status = f[i++];
        const uint8_t last = status >> 7;
        const uint8_t stage = (status >> 4) & 0x07;
        const uint8_t incident_id = status & 0x0F;
        r.msgs.emplace_back(1, strprintf("Last=%u", last));
        r.msgs.emplace_back(1, strprintf("Stage=%u (%s)",
                    stage, fig0_15_stage_name(stage)));
        r.msgs.emplace_back(1, strprintf("Incident Id=%u", incident_id));
    }

    if (phase >= 2 and i != figlen) {
        r.errors.push_back("Sustain and End forms must not contain a Status field or location codes");
        return r;
    }

    bool first_location = true;
    uint8_t nff = 0;
    while (i < figlen) {
        if (phase > 1) {
            r.errors.push_back("Location codes are only valid in Pre-trigger and Trigger forms");
            break;
        }
        if (figlen - i < 2) {
            r.errors.push_back("Location code is truncated");
            break;
        }

        const uint8_t nff_zone = f[i++];
        const uint8_t code_format = f[i++];
        const uint8_t this_nff = nff_zone >> 6;
        const uint8_t zone = nff_zone & 0x3F;
        const bool subcodes_present = (code_format & 0x80) != 0;
        const uint8_t num_digits = (code_format >> 4) & 0x07;
        const uint8_t digit1 = code_format & 0x0F;

        if (first_location) {
            nff = this_nff;
            r.msgs.emplace_back(1, strprintf("NFF=%u", nff));
            first_location = false;
        }
        else if (this_nff != nff) {
            r.errors.push_back("NFF differs between location codes in the same FIG");
        }

        if (num_digits > 5 or (subcodes_present and num_digits > 4)) {
            r.errors.push_back(strprintf("Invalid location code Num digits=%u", num_digits));
            break;
        }

        const size_t digit_bytes = (num_digits + 1) / 2;
        const size_t subcode_bytes = subcodes_present ? 2 : 0;
        if (figlen - i < digit_bytes + subcode_bytes) {
            r.errors.push_back("Location code is truncated");
            break;
        }

        std::vector<uint8_t> location_digits = { digit1 };
        std::string digits = strprintf("%X", digit1);
        for (size_t digit = 0; digit < num_digits; digit++) {
            const uint8_t packed_digits = f[i + digit / 2];
            const uint8_t value = (digit % 2 == 0) ?
                (packed_digits >> 4) : (packed_digits & 0x0F);
            location_digits.push_back(value);
            digits += strprintf("%X", value);
        }

        if ((num_digits & 1) != 0 and
                (f[i + digit_bytes - 1] & 0x0F) != 0) {
            r.errors.push_back("Location code padding is not zero");
        }
        i += digit_bytes;

        std::string location = strprintf("Location code: Zone=%u, code=%s",
                zone, digits.c_str());
        uint16_t subcodes = 0;
        if (subcodes_present) {
            subcodes = (static_cast<uint16_t>(f[i]) << 8) | f[i + 1];
            location += strprintf(", Sub-codes=0x%04X", subcodes);
            i += 2;
        }
        r.msgs.emplace_back(1, location);

        fig0_15_bounds_t bounds;
        bool polar_zone_envelope;
        if (not fig0_15_get_location_bounds(
                    zone, location_digits, subcodes_present,
                    bounds, polar_zone_envelope)) {
            r.errors.push_back(strprintf(
                        "Cannot derive coordinates for Zone=%u, code=%s",
                        zone, digits.c_str()));
            continue;
        }

        if (subcodes_present) {
            bool first_subarea = true;
            fig0_15_bounds_t envelope = bounds;
            for (uint8_t subarea = 0; subarea < 16; subarea++) {
                if ((subcodes & (1u << subarea)) == 0) {
                    continue;
                }

                fig0_15_bounds_t subarea_bounds = bounds;
                fig0_15_subdivide(subarea_bounds, subarea);
                if (first_subarea) {
                    envelope = subarea_bounds;
                    first_subarea = false;
                }
                else {
                    envelope.south = std::min(envelope.south, subarea_bounds.south);
                    envelope.north = std::max(envelope.north, subarea_bounds.north);
                    envelope.west = std::min(envelope.west, subarea_bounds.west);
                    envelope.east = std::max(envelope.east, subarea_bounds.east);
                }
            }
            if (first_subarea) {
                r.errors.push_back("Sub-codes field selects no location sub-areas");
            }
            else {
                r.msgs.emplace_back(2, strprintf(
                            "Sub-coded area envelope: %s",
                            fig0_15_format_bounds(envelope).c_str()));
            }
        }
        else {
            r.msgs.emplace_back(2, strprintf("%s: %s",
                        polar_zone_envelope ? "Polar-zone bounding envelope" : "Coordinates",
                        fig0_15_format_bounds(bounds).c_str()));
        }
    }

    if (phase <= 1) {
        if (first_location) {
            r.msgs.emplace_back(1, "Alert area=entire ensemble coverage");
        }
        else {
            r.msgs.emplace_back(1, strprintf("Further FIG 0/15 instances expected=%u", nff));
        }
    }

    return r;
}
