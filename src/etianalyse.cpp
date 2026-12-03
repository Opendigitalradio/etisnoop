/*
    Copyright (C) 2014 CSP Innovazione nelle ICT s.c.a r.l. (http://www.csp.it/)
    Copyright (C) 2015 Data Path
    Copyright (C) 2025 Matthias P. Braendli (http://www.opendigitalradio.org)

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

    Authors:
         Sergio Sagliocco <sergio.sagliocco@csp.it>
         Matthias P. Braendli <matthias@mpb.li>
                   / |  |-  ')|)  |-|_ _ (|,_   .|  _  ,_ \
         Data Path \(|(||_(|/_| (||_||(a)_||||(|||.(_()|||/

*/

#ifdef HAVE_CONFIG_H
#  include "config.h"
#endif

#include <algorithm>
#include "etianalyse.hpp"
#include "etiinput.hpp"
#include "figs.hpp"

extern "C" {
#include "lib_crc.h"
}

#include "utils.hpp"

using namespace std;

// Signal handler flag
std::atomic<bool> quit(false);

static string yaml_quote(const string& value)
{
    static const char hex[] = "0123456789ABCDEF";
    string quoted;
    quoted.reserve(value.size() + 2);
    quoted += '"';

    for (size_t i = 0; i < value.size(); ++i) {
        const auto c = static_cast<unsigned char>(value[i]);
        switch (c) {
            case '"': quoted += "\\\""; break;
            case '\\': quoted += "\\\\"; break;
            case '\0': quoted += "\\0"; break;
            case '\a': quoted += "\\a"; break;
            case '\b': quoted += "\\b"; break;
            case '\t': quoted += "\\t"; break;
            case '\n': quoted += "\\n"; break;
            case '\v': quoted += "\\v"; break;
            case '\f': quoted += "\\f"; break;
            case '\r': quoted += "\\r"; break;
            case 0x1b: quoted += "\\e"; break;
            case 0xc2:
                if (i + 1 < value.size()) {
                    const auto next = static_cast<unsigned char>(value[i + 1]);
                    if (next >= 0x80 && next <= 0x9f) {
                        if (next == 0x85) {
                            quoted += "\\N";
                        }
                        else {
                            quoted += "\\x";
                            quoted += hex[next >> 4];
                            quoted += hex[next & 0x0f];
                        }
                        ++i;
                        break;
                    }
                }
                quoted += static_cast<char>(c);
                break;
            case 0xe2:
                if (i + 2 < value.size() &&
                        static_cast<unsigned char>(value[i + 1]) == 0x80 &&
                        (static_cast<unsigned char>(value[i + 2]) == 0xa8 ||
                         static_cast<unsigned char>(value[i + 2]) == 0xa9)) {
                    quoted += static_cast<unsigned char>(value[i + 2]) == 0xa8 ?
                        "\\L" : "\\P";
                    i += 2;
                    break;
                }
                quoted += static_cast<char>(c);
                break;
            default:
                if (c < 0x20 || c == 0x7f) {
                    quoted += "\\x";
                    quoted += hex[c >> 4];
                    quoted += hex[c & 0x0f];
                }
                else {
                    quoted += static_cast<char>(c);
                }
                break;
        }
    }

    quoted += '"';
    return quoted;
}

static void print_subchannel_statistics(
        FILE* stat_fd,
        ensemble_database::ensemble_t& ensemble,
        uint8_t subchannel_id)
{
    try {
        const auto& subch = ensemble.get_subchannel(subchannel_id);
        fprintf(stat_fd, "      subchannel:\n");
        fprintf(stat_fd, "          id: %d\n", subch.id);
        fprintf(stat_fd, "          SAd: %d\n", subch.start_addr);

        using ensemble_database::subchannel_t;
        switch (subch.protection_type) {
            case subchannel_t::protection_type_t::EEP:
                switch (subch.protection_option) {
                    case subchannel_t::protection_eep_option_t::EEP_A:
                        fprintf(stat_fd, "          protection: EEP %d-A\n",
                                subch.protection_level + 1);
                        break;
                    case subchannel_t::protection_eep_option_t::EEP_B:
                        fprintf(stat_fd, "          protection: EEP %d-B\n",
                                subch.protection_level + 1);
                        break;
                    default:
                        fprintf(stat_fd, "          protection: unknown\n");
                        break;
                }

                fprintf(stat_fd, "          size: %d\n", subch.size);
                break;
            case subchannel_t::protection_type_t::UEP:
                fprintf(stat_fd, "          table_switch: %d\n", subch.table_switch);
                fprintf(stat_fd, "          table_index: %d\n", subch.table_index);
                break;
        }
    }
    catch (const ensemble_database::not_found&) {
        fprintf(stat_fd, "      subchannel: not found\n");
    }
}

bool
eti_analyse_config_t::is_fig_to_be_printed(int type, int extension) const
{
    if (figs_to_display.empty()) {
        return true;
    }

    return std::find(
            figs_to_display.begin(),
            figs_to_display.end(),
            make_pair(type, extension)) != figs_to_display.end();
}

static
string replace_first(const string& source, const string& from, const string& to)
{
    string s(source);
    size_t i = s.find(from);
    if (i != string::npos) {
        s.replace(i, from.length(), to);
    }
    return s;
}

static void print_fig_result(const fig_result_t& fig_result, const display_settings_t& disp)
{
    if (not disp.should_print()) {
        return;
    }

    for (const auto& msg : fig_result.msgs) {
        std::string s;
        for (int i = 0; i < msg.level; i++) {
            s += " ";
        }
        s += replace_first(msg.msg, "=", ": ");
        for (int i = 0; i < disp.get_indent(); i++) {
            printf(" ");
        }
        printf("%s\n", s.c_str());
    }
    if (not fig_result.errors.empty()) {
        fflush(stdout);
        for (const auto& err : fig_result.errors) {
            fprintf(stderr, "ERRORS: %s\n" , err.c_str());
        }
    }
}

void ETI_Analyser::analyse()
{
    if (config.etifd != nullptr) {
        return eti_analyse();
    }
    else if (config.ficfd != nullptr) {
        return fic_analyse();
    }
}

void ETI_Analyser::eti_analyse()
{
    uint8_t p[ETINIPACKETSIZE];
    string desc;
    char prevsync[3]={0x00,0x00,0x00};
    uint8_t ficf,nst,fp,mid,ficl;
    uint16_t fl,crch;
    uint16_t crc;
    uint8_t scid,tpl;
    uint16_t sad[64],stl[64];
    char sdesc[256];
    uint32_t frame_nb = 0, frame_sec = 0, frame_ms = 0;

    static int last_fct = -1;

    bool running = true;
    size_t num_frames = 0;

    int stream_type = ETI_STREAM_TYPE_NONE;
    if (identify_eti_format(config.etifd, &stream_type) == -1) {
        fprintf(stderr, "Could not identify stream type\n");

        running = false;
    }
    else {
        fprintf(stderr, "Identified ETI type ");
        if (stream_type == ETI_STREAM_TYPE_RAW)
            fprintf(stderr, "RAW\n");
        else if (stream_type == ETI_STREAM_TYPE_STREAMED)
            fprintf(stderr, "STREAMED\n");
        else if (stream_type == ETI_STREAM_TYPE_FRAMED)
            fprintf(stderr, "FRAMED\n");
        else
            fprintf(stderr, "?\n");
    }

    while (running) {
        const bool filter_figs = not config.figs_to_display.empty();
        display_settings_t disp(not filter_figs, 0);

        int ret = get_eti_frame(config.etifd, stream_type, p);
        if (ret == -1) {
            fflush(stdout);
            fprintf(stderr, "ETI file read error\n");
            break;
        }
        else if (ret == 0) {
            fflush(stdout);
            fprintf(stderr, "End of ETI\n");
            break;
        }

        // Timestamp and Frame Number
        uint32_t frame_h = (frame_sec / 3600);
        uint32_t frame_m = (frame_sec - (frame_h * 3600)) / 60;
        uint32_t frame_s = (frame_sec - (frame_h * 3600) - (frame_m * 60));
        if (not filter_figs) {
            printf("---\n");
            printf("Frame: %d\n", frame_nb);
            printf("Time: %02d:%02d:%02d.%03d\n", frame_h, frame_m, frame_s, frame_ms);
        }
        frame_ms += 24; // + 24 ms
        if (frame_ms >= 1000) {
            frame_ms -= 1000;
            frame_sec++;
        }
        frame_nb++;

        // SYNC
        disp.printbuf("SYNC", p, 4);

        // SYNC - ERR
        if (p[0] == 0xFF) {
            disp.indent().printbuf("ERR", p, 1, "", "No Error");
        }
        else {
            disp.indent().printbuf("ERR", p, 1, "", "Error");
            if (!config.ignore_error) {
                fflush(stdout);
                fprintf(stderr, "Aborting because of SYNC error\n");
                break;
            }
        }

        // SYNC - FSYNC

        if (memcmp(prevsync, "\x00\x00\x00", 3) == 0) {
            if ( (memcmp(p + 1, "\x07\x3a\xb6", 3) == 0) ||
                 (memcmp(p + 1, "\xf8\xc5\x49", 3) == 0) ) {
                desc = "OK";
                memcpy(prevsync, p+1, 3);
            }
            else {
                desc = "Wrong FSYNC";
                memcpy(prevsync, "\x00\x00\x00", 3);
            }
        }
        else if (memcmp(prevsync, "\x07\x3a\xb6", 3) == 0) {
            if (memcmp(p + 1, "\xf8\xc5\x49", 3) != 0) {
                desc = "Wrong FSYNC";
                memcpy(prevsync, "\x00\x00\x00", 3);
            } else {
                desc = "OK";
                memcpy(prevsync, p + 1, 3);
            }
        }
        else if (memcmp(prevsync, "\xf8\xc5\x49", 3) == 0) {
            if (memcmp(p + 1, "\x07\x3a\xb6", 3) != 0) {
                desc = "Wrong FSYNC";
                memcpy(prevsync, "\x00\x00\x00", 3);
            } else {
                desc = "OK";
                memcpy(prevsync, p + 1, 3);
            }
        }
        disp.indent().printbuf("FSYNC", p + 1, 3, "", desc);

        // LIDATA
        disp.printbuf("LIDATA");
        // LIDATA - FC
        auto disp_lidata = disp.indent();
        disp_lidata.printbuf("FC", p+4, 4, "Frame Characterization field");

        auto disp_fc = disp_lidata.indent();
        // LIDATA - FC - FCT
        int fct = p[4];
        disp_fc.printbuf("FCT", p+4, 1, "Frame Count", to_string(fct));
        if (last_fct != -1) {
            if ((last_fct + 1) % 250 != fct) {
                fflush(stdout);
                fprintf(stderr, "Error: FCT not contiguous\n");
            }
        }
        last_fct = fct;
        // LIDATA - FC - FICF
        ficf = (p[5] & 0x80) >> 7;

        {
            stringstream ss;
            if (ficf == 1) {
                ss << "FIC Information are present";
            }
            else {
                ss << "FIC Information are not present";
            }

            disp_fc.printbuf("FICF", nullptr, 0, ss.str(), to_string(ficf));
        }

        // LIDATA - FC - NST
        nst = p[5] & 0x7F;
        {
            disp_fc.printbuf("NST", nullptr, 0, "Number of streams", to_string(nst));
        }

        // LIDATA - FC - FP
        fp = (p[6] & 0xE0) >> 5;
        {
            stringstream ss;
            ss << (int)fp;
            disp_fc.printbuf("FP", &fp, 1, "Frame Phase", to_string(fp));
        }

        // LIDATA - FC - MID
        mid = (p[6] & 0x18) >> 3;
        {
            string modestr;
            if (mid != 0) {
                modestr = to_string(mid);
            }
            else {
                modestr = "4";
            }
            disp_fc.printbuf("MID", &mid, 1, "Mode Identity", modestr);
            set_mode_identity(mid);
        }

        // LIDATA - FC - FL
        fl = (p[6] & 0x07) * 256uL + p[7];
        {
            disp_fc.printbuf("FL", nullptr, 0, "Frame Length in words", to_string(fl));
        }

        if (ficf == 0) {
            ficl = 0;
        }
        else if (mid == 3) {
            ficl = 32;
        }
        else {
            ficl = 24;
        }

        // STC
        disp.printvalue("STC");

        for (int i=0; i < nst; i++) {
            auto d = disp.indent();
            d.printsequencestart();

            d.printbuf("Stream Number", p + 8 + 4*i, 4, "", to_string(i));
            scid = (p[8 + 4*i] & 0xFC) >> 2;

            d.printvalue("SCID", "Sub-channel Identifier", to_string(scid));
            sad[i] = (p[8+4*i] & 0x03) * 256uL + p[9+4*i];

            d.printvalue("SAD", "Sub-channel Start Address", to_string(sad[i]));
            tpl = (p[10+4*i] & 0xFC) >> 2;

            if ((tpl & 0x20) >> 5 == 1) {
                uint8_t opt, plevel;
                string plevelstr;
                string rate;
                int num_cu = 0;
                opt = (tpl & 0x1c) >> 2;
                plevel = (tpl & 0x03);
                if (opt == 0x00) {
                    if (plevel == 0) {
                        plevelstr = "1-A";
                        rate = "1/4";
                        num_cu = 16;
                    }
                    else if (plevel == 1) {
                        plevelstr = "2-A";
                        rate = "3/8";
                        num_cu = 8;
                    }
                    else if (plevel == 2) {
                        plevelstr = "3-A";
                        rate = "1/2";
                        num_cu = 6;
                    }
                    else if (plevel == 3) {
                        plevelstr = "4-A";
                        rate = "3/4";
                        num_cu = 4;
                    }
                }
                else if (opt == 0x01) {
                    if (plevel == 0) {
                        plevelstr = "1-B";
                        rate = "4/9";
                        num_cu = 27;
                    }
                    else if (plevel == 1) {
                        plevelstr = "2-B";
                        rate = "4/7";
                        num_cu = 21;
                    }
                    else if (plevel == 2) {
                        plevelstr = "3-B";
                        rate = "4/6";
                        num_cu = 18;
                    }
                    else if (plevel == 3) {
                        plevelstr = "4-B";
                        rate = "4/5";
                        num_cu = 15;
                    }
                }
                else {
                    plevelstr = "Unknown option " + to_string(opt);
                }
                d.printvalue("TPL", "Sub-channel Type and Protection Level");
                d.printvalue("EEP", "Equal Error Protection", to_string(tpl));
                d.printvalue("Level", "", plevelstr);
                if (not rate.empty()) {
                    d.printvalue("Rate", "", rate);
                }
                if (num_cu) {
                    d.printvalue("CUs", "", to_string(num_cu));
                }
            }
            else {
                uint8_t tsw, uepidx;
                tsw = (tpl & 0x08);
                uepidx = tpl & 0x07;
                d.printvalue("TPL", "Sub-channel Type and Protection Level");
                d.printvalue("UEP", "Unequal Error Protection", to_string(tpl));
                d.printvalue("Table switch", "", to_string(tsw));
                d.printvalue("Index", "", to_string(uepidx));
            }
            stl[i] = (p[10+4*i] & 0x03) * 256uL +
                      p[11+4*i];
            d.printvalue("STL", "Sub-channel Stream Length", to_string(stl[i]));
            d.printvalue("bitrate", "kbit/s", to_string(stl[i]*8/3));

            if (config.statistics and config.streams_to_decode.count(scid) == 0) {
                config.streams_to_decode.emplace(std::piecewise_construct,
                        std::make_tuple(scid),
                        std::make_tuple(scid, false)); // do not dump to file
            }

            if (config.streams_to_decode.count(scid) > 0) {
                config.streams_to_decode.at(scid).set_subchannel_index(stl[i]/3);
                config.streams_to_decode.at(scid).stream_index = i;
            }
        }

        // EOH
        disp.printvalue("EOH");
        auto disp_eoh = disp.indent();
        disp_eoh.printbuf("EOH",  p + 8 + 4*nst, 4, "End Of Header");

        uint16_t mnsc = read_u16_from_buf(p + (8 + 4*nst));
        auto disp_mnsc = disp_eoh.indent();
        disp_mnsc.printbuf("MNSC", p+8+4*nst, 2, "Multiplex Network Signalling Channel", strprintf("%04x", mnsc));

        crch = read_u16_from_buf(p + (8 + 4*nst + 2));
        crc  = 0xffff;

        for (int i=4; i < 8 + 4*nst + 2; i++) {
            crc = update_crc_ccitt(crc, p[i]);
        }
        crc =~ crc;

        if (crc == crch) {
            sprintf(sdesc, "OK");
        }
        else {
            sprintf(sdesc, "Mismatch: %02x",crc);
        }

        disp_mnsc.printbuf("Header CRC", p + 8 + 4*nst + 2, 2, "", sdesc);

        // MST - FIC
        disp.printvalue("MST");
        auto disp_mst = disp.indent();
        if (ficf == 1) {
            uint8_t *fib, *fig;

            FIGalyser figs;

            uint8_t ficdata[32*4];
            memcpy(ficdata, p + 12 + 4*nst, ficl*4);
            disp_mst.printvalue("FIG Length",  "FIC length in bytes", to_string(ficl*4));
            disp_mst.printvalue("FIC");
            fib = p + 12 + 4*nst;

            for (int fib_ix = 0; fib_ix < ficl*4/32; fib_ix++) {
                auto d = disp_mst.indent();
                d.printsequencestart();
                d.printvalue("FIB", "", to_string(fib_ix));
                fig=fib;
                figs.set_fib(fib_ix);
                rate_new_fib(fib_ix);

                const uint16_t figcrc = read_u16_from_buf(fib + 30);
                crc = 0xffff;
                for (int j = 0; j < 30; j++) {
                    crc = update_crc_ccitt(crc, fib[j]);
                }
                crc =~ crc;
                const bool crccorrect = (crc == figcrc);
                if (crccorrect)
                    d.printvalue("CRC", "", "OK");
                else {
                    d.printvalue("CRC", "",
                            strprintf("Mismatch: %04x %04x", crc, figcrc));
                }

                if (crccorrect or config.ignore_error) {
                    d.printvalue("FIGs");

                    int figcount = 0;
                    while (true) {
                        uint8_t figtype, figlen;
                        figtype = (fig[0] & 0xE0) >> 5;

                        if (figtype == 7) break;

                        figlen = fig[0] & 0x1F;

                        decodeFIG(config, figs, fig+1, figlen, figtype, d, crccorrect,
                                frame_nb - 1, fib_ix);
                        fig += figlen + 1;
                        figcount += figlen + 1;
                        if (figcount >= 29) break;
                    }

                    rate_announce_fig_byte_count(fib_ix, figcount);
                }

                fib += 32;
            }

            if (config.analyse_fic_carousel) {
                figs.analyse(get_mode_identity());
            }
        }

        disp_mst.printvalue("MSC");
        int offset = 0;
        for (int i=0; i < nst; i++) {
            uint8_t streamdata[684*8];
            memcpy(streamdata, p + 12 + 4*nst + ficf*ficl*4 + offset, stl[i]*8);
            offset += stl[i] * 8;
            auto disp_st = disp_mst.indent();
            disp_st.printsequencestart();
            disp_st.printvalue("Id", "", to_string(i));
            disp_st.printvalue("Length", "", to_string(stl[i]*8));

            int subchid = -1;
            for (const auto& el : config.streams_to_decode) {
                if (el.second.stream_index == i) {
                    subchid = el.first;
                    break;
                }
            }
            disp_st.printvalue("Selected for decoding", "", (subchid == -1 ? "false" : "true"));

            disp_st.printbuf("Data", streamdata, stl[i]*8);

            if (subchid != -1) {
                auto& stream = config.streams_to_decode.at(subchid);
                if (ensemble.packet_mode_subchannels.count(subchid) != 0) {
                    stream.disable_audio_decoding();
                }
                stream.push(streamdata, stl[i]*8);
            }
        }

        //* EOF (4 Bytes)
        auto disp_eof = disp.indent();
        disp_eof.printbuf("EOF", p + 12 + 4*nst + ficf*ficl*4 + offset, 4);

        // CRC (2 Bytes)
        crch = read_u16_from_buf(p + (12 + 4*nst + ficf*ficl*4 + offset));
        crc = 0xffff;

        for (int i = 12 + 4*nst; i < 12 + 4*nst + ficf*ficl*4 + offset; i++) {
            crc = update_crc_ccitt(crc, p[i]);
        }
        crc =~ crc;
        if (crc == crch)
            sprintf(sdesc, "OK");
        else
            sprintf(sdesc, "Mismatch: %02x", crc);

        disp_eof.indent().printbuf("CRC", p + 12 + 4*nst + ficf*ficl*4 + offset, 2, "", sdesc);

        // RFU (2 Bytes)
        disp_eof.indent().printbuf("RFU", p + 12 + 4*nst + ficf*ficl*4 + offset + 2, 2);

        //* TIST (4 Bytes)
        const size_t tist_ix = 12 + 4*nst + ficf*ficl*4 + offset + 4;
        uint32_t TIST = (uint32_t)(p[tist_ix]) << 24 |
                        (uint32_t)(p[tist_ix+1]) << 16 |
                        (uint32_t)(p[tist_ix+2]) << 8 |
                        (uint32_t)(p[tist_ix+3]);

        sprintf(sdesc, "%f", (TIST & 0xFFFFFF) / 16384.0);
        auto disp_tist = disp.indent();
        disp_tist.printbuf("TIST", p + tist_ix, 4, "Time Stamp (ms)", sdesc);

        if (config.analyse_fig_rates and (fct % 250) == 0) {
            rate_display_analysis(config.analyse_fig_rates_per_second);
        }

        num_frames++;
        if (config.num_frames_to_decode > 0 and
                num_frames >= config.num_frames_to_decode) {
            fflush(stdout);
            fprintf(stderr, "Decoded %zu ETI frames\n", num_frames);
            break;
        }

        if (quit.load()) running = false;
    }

    write_statistics();


    if (config.decode_watermark) {
        std::string watermark(wm_decoder.calculate_watermark());
        printf("Watermark: %s\n", watermark.c_str());
    }

    if (config.analyse_fig_rates) {
        rate_display_analysis(config.analyse_fig_rates_per_second);
    }

    figs_cleardb();
}

void ETI_Analyser::write_statistics()
{
    if (not config.statistics) {
        return;
    }

    FILE *stat_fd = fopen(config.statistics_filename.c_str(), "w");
    if (stat_fd == nullptr) {
        fflush(stdout);
        fprintf(stderr, "Could not open statistics file: %s\n",
                strerror(errno));
        return;
    }

    fprintf(stat_fd, "# Statistics from ETISnoop. This file should be valid YAML\n");
    fprintf(stat_fd, "---\n");
    fprintf(stat_fd, "ensemble:\n");
    fprintf(stat_fd, "    id: 0x%x\n", ensemble.EId);
    fprintf(stat_fd, "    label: %s\n", yaml_quote(ensemble.label.label()).c_str());
    fprintf(stat_fd, "    shortlabel: %s\n", yaml_quote(ensemble.label.shortlabel()).c_str());
    fprintf(stat_fd, "audio:\n");

    for (const auto& snoop : config.streams_to_decode) {
        if (ensemble.packet_mode_subchannels.count(snoop.first) != 0) {
            continue;
        }

        bool corresponding_service_found = false;
        bool data_service_found = false;

        for (const auto& service : ensemble.services) {
            for (const auto& component : service.components) {
                if (component.subchId == snoop.first &&
                        component.transport_mode ==
                            ensemble_database::component_t::transport_mode_t::AUDIO_STREAM) {
                    if (not service.programme_not_data) {
                        data_service_found = true;
                        continue;
                    }

                    corresponding_service_found = true;
                    fprintf(stat_fd, "    - service_id: 0x%x\n", service.id);
                    fprintf(stat_fd, "      subchannel_id: 0x%x\n", component.subchId);
                    fprintf(stat_fd, "      label: %s\n", yaml_quote(service.label.label()).c_str());
                    fprintf(stat_fd, "      shortlabel: %s\n", yaml_quote(service.label.shortlabel()).c_str());
                    fprintf(stat_fd, "      extended_label: %s\n", yaml_quote(service.label.assemble()).c_str());

                    print_subchannel_statistics(stat_fd, ensemble, component.subchId);
                }
            }
        }

        if (data_service_found and not corresponding_service_found) {
            continue;
        }

        if (not corresponding_service_found) {
            fprintf(stat_fd, "    - service_id: unknown\n");
        }

        const auto& stat = snoop.second.get_audio_statistics();
        fprintf(stat_fd, "      audio:\n");
        fprintf(stat_fd, "          average: %d %d\n",
                absolute_to_dB(stat.average_level_left),
                absolute_to_dB(stat.average_level_right));
        fprintf(stat_fd, "          peak: %d %d\n",
                absolute_to_dB(stat.peak_level_left),
                absolute_to_dB(stat.peak_level_right));
    }

    bool data_services_written = false;
    for (const auto& service : ensemble.services) {
        for (const auto& component : service.components) {
            if (service.programme_not_data &&
                    component.transport_mode ==
                        ensemble_database::component_t::transport_mode_t::AUDIO_STREAM) {
                continue;
            }

            if (not data_services_written) {
                fprintf(stat_fd, "data:\n");
                data_services_written = true;
            }

            fprintf(stat_fd, "    - service_id: 0x%x\n", service.id);
            if (component.subchId == 255) {
                fprintf(stat_fd, "      subchannel_id: unknown\n");
            }
            else {
                fprintf(stat_fd, "      subchannel_id: 0x%x\n", component.subchId);
            }
            if (component.scids != 255) {
                fprintf(stat_fd, "      scids: 0x%x\n", component.scids);
            }
            if (component.transport_mode ==
                    ensemble_database::component_t::transport_mode_t::PACKET) {
                fprintf(stat_fd, "      scid: 0x%x\n", component.scid);
                if (component.subchId == 255) {
                    fprintf(stat_fd, "      packet_address: unknown\n");
                }
                else {
                    fprintf(stat_fd, "      packet_address: 0x%x\n",
                            component.packet_address);
                }
            }
            fprintf(stat_fd, "      label: %s\n", yaml_quote(service.label.label()).c_str());
            fprintf(stat_fd, "      shortlabel: %s\n", yaml_quote(service.label.shortlabel()).c_str());
            fprintf(stat_fd, "      extended_label: %s\n",
                    yaml_quote(service.label.assemble()).c_str());

            const auto component_extended_label = component.label.assemble();
            const auto component_label = component_extended_label.empty() ?
                component.label.label() : component_extended_label;
            if (not component_label.empty()) {
                fprintf(stat_fd, "      component_label: %s\n",
                        yaml_quote(component_label).c_str());
            }

            if (component.transport_mode !=
                    ensemble_database::component_t::transport_mode_t::FIDC &&
                    component.subchId != 255) {
                print_subchannel_statistics(stat_fd, ensemble, component.subchId);
            }
        }
    }

    if (not data_services_written) {
        fprintf(stat_fd, "data: []\n");
    }

    fclose(stat_fd);
}

void ETI_Analyser::fic_analyse()
{
    constexpr size_t statistics_update_interval = 30;
    bool running = true;
    int i = 0;
    size_t fib_number = 0;
    while (running) {
        FIGalyser figs;
        uint8_t fib[32];
        if (fread(fib, 32, 1, config.ficfd) == 0) {
            break;
        }

        const bool filter_figs = not config.figs_to_display.empty();
        if (not filter_figs) {
            printf("---\n");
        }
        display_settings_t fib_disp(not filter_figs, 0);
        fib_disp.printvalue("LIDATA");
        auto disp_fic = fib_disp.indent();
        disp_fic.printvalue("FIC");
        auto disp_fib = disp_fic.indent();
        disp_fib.printsequencestart();
        disp_fib.printvalue("FIB", "", to_string(i));
        figs.set_fib(i);
        rate_new_fib(i);

        const uint16_t figcrc = read_u16_from_buf(fib + 30);
        uint16_t crc = 0xffff;
        for (int j = 0; j < 30; j++) {
            crc = update_crc_ccitt(crc, fib[j]);
        }
        crc =~ crc;
        const bool crccorrect = (crc == figcrc);
        if (crccorrect)
            disp_fib.printvalue("CRC", "", "OK");
        else {
            disp_fib.printvalue("CRC", "",
                    strprintf("Mismatch: %04x %04x", crc, figcrc));
        }

        if (crccorrect or config.ignore_error) {
            disp_fib.printvalue("FIGs");

            uint8_t *fig = fib;
            bool endmarker = false;
            int figcount = 0;
            while (!endmarker) {
                uint8_t figtype, figlen;
                figtype = (fig[0] & 0xE0) >> 5;
                if (figtype != 7) {
                    figlen = fig[0] & 0x1F;

                    decodeFIG(config, figs, fig+1, figlen, figtype, disp_fib, crccorrect,
                            fib_number / 3, fib_number % 3);
                    fig += figlen + 1;
                    figcount += figlen + 1;
                    if (figcount >= 29)
                        endmarker = true;
                }
                else {
                    endmarker = true;
                }
            }
        }

        if (quit.load()) running = false;

        if (config.analyse_fic_carousel) {
            figs.analyse(1);
        }

        i = (i+1) % 3;
        fib_number++;

        if (i == 0 and fib_number % statistics_update_interval == 0) {
            write_statistics();
        }
    }

    write_statistics();
}

void ETI_Analyser::decodeFIG(
        const eti_analyse_config_t &config,
        FIGalyser &figs,
        uint8_t* f,
        uint8_t figlen,
        uint16_t figtype,
        display_settings_t disp,
        bool fibcrccorrect,
        size_t frame_number,
        int fib_index)
{
    const bool filter_figs = not config.figs_to_display.empty();
    auto fig_display = [&](int type, int extension) {
        if (not config.is_fig_to_be_printed(type, extension)) {
            return display_settings_t(false, 0);
        }
        if (filter_figs) {
            printf("---\nFrame: %zu\nFIB: %d\nFIGs:\n",
                    frame_number, fib_index);
            return display_settings_t(true, 1);
        }
        return disp.indent();
    };

    switch (figtype) {
        case 0:
            {
                fig0_common_t fig0(f, figlen, ensemble, wm_decoder);
                fig0.fibcrccorrect = fibcrccorrect;

                auto d = fig_display(figtype, fig0.ext());
                d.printsequencestart();

                d.printvalue("FIG", "", strprintf("0/%d", fig0.ext()));
                d.printbuf("Data", f, figlen);

                auto disp_details = d.indent();
                disp_details.printvalue("Length", "", to_string(figlen));
                disp_details.printvalue("OE", "", to_string(fig0.oe()));
                disp_details.printvalue("C/N", "", to_string(fig0.cn()));
                disp_details.printvalue("P/D", "", to_string(fig0.pd()));

                figs.push_back(figtype, fig0.ext(), figlen);

                auto fig_result = fig0_select(fig0, d);
                fig_result.figtype = figtype;
                fig_result.figext = fig0.ext();
                d.printvalue("Decoding");
                print_fig_result(fig_result, d.indent());

                rate_announce_fig(figtype, fig0.ext(), fig_result.complete, figlen);
            }
            break;

        case 1:
            {// SHORT LABELS
                fig1_common_t fig1(ensemble, f, figlen);
                fig1.fibcrccorrect = fibcrccorrect;

                auto d = fig_display(figtype, fig1.ext());
                d.printsequencestart();

                d.printvalue("FIG", "", strprintf("1/%d", fig1.ext()));
                d.printbuf("Data", f, figlen);

                auto disp_details = d.indent();
                disp_details.printvalue("Length", "", to_string(figlen));
                disp_details.printvalue("OE", "", to_string(fig1.oe()));

                figs.push_back(figtype, fig1.ext(), figlen);

                auto fig_result = fig1_select(fig1, d);
                fig_result.figtype = figtype;
                fig_result.figext = fig1.ext();
                d.printvalue("Decoding");
                print_fig_result(fig_result, d.indent());
                rate_announce_fig(figtype, fig1.ext(), fig_result.complete, figlen);
            }
            break;
        case 2:
            {// EXTENDED LABELS
                fig2_common_t fig2(ensemble, f, figlen);

                auto d = fig_display(figtype, fig2.ext());
                d.printsequencestart();
                auto fig_result = fig2_select(fig2, d);

                d.printvalue("FIG", "", strprintf("2/%d", fig2.ext()));

                d.printbuf("Data", f, figlen);

                d.printvalue("Length", "", to_string(figlen));

                figs.push_back(figtype, fig2.ext(), figlen);

                d.printvalue("Decoding");
                print_fig_result(fig_result, d.indent());
                rate_announce_fig(figtype, fig2.ext(), fig_result.complete, figlen);
            }
            break;
        case 5:
            {// FIDC
                uint16_t ext;

                uint8_t d1 = (f[0] & 0x80) >> 7;
                uint8_t d2 = (f[0] & 0x40) >> 6;
                uint8_t tcid = (f[0] & 0x38) >> 5;
                ext = f[0] & 0x07;

                auto d = fig_display(figtype, ext);
                d.printsequencestart();

                d.printvalue("FIG", "", strprintf("5/%d", ext));

                d.printbuf("Data", f, figlen);

                auto disp_detail = d.indent();
                disp_detail.printvalue("Length", "", to_string(figlen));
                disp_detail.printvalue("D1", "", to_string(d1));
                disp_detail.printvalue("D2", "", to_string(d2));
                disp_detail.printvalue("TCId", "", to_string(tcid));

                figs.push_back(figtype, ext, figlen);

                bool complete = true; // TODO verify
                rate_announce_fig(figtype, ext, complete, figlen);
            }
            break;
        case 6:
            {// Conditional access
                fflush(stdout);
                fprintf(stderr, "ERROR: ETI contains unsupported FIG 6\n");
                disp.printvalue("FIG", "", "6 - unsupported");
            }
            break;
        default:
            {
                fflush(stdout);
                fprintf(stderr, "ERROR: ETI contains unknown FIG %d\n", figtype);
                disp.printvalue("FIG", "", strprintf("%d - unsupported", figtype));
            }
            break;
    }
}
