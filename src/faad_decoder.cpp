/*
    Copyright (C) 2017 Matthias P. Braendli (http://www.opendigitalradio.org)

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

    faad_decoder.cpp
        Use libfaad to decode the AAC content of the DAB+ subchannel

    Authors:
         Matthias P. Braendli <matthias@mpb.li>
*/

#include "faad_decoder.hpp"
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <cassert>
#include <string>
#include <sstream>
#include <vector>

using namespace std;

namespace {
class BitWriter {
    public:
        void write(uint32_t value, unsigned bit_count)
        {
            for (unsigned bit = bit_count; bit > 0; bit--) {
                if ((m_bit_count % 8) == 0) {
                    m_data.push_back(0);
                }
                m_data.back() |= ((value >> (bit - 1)) & 1) << (7 - (m_bit_count % 8));
                m_bit_count++;
            }
        }

        void write_bytes(const vector<uint8_t>& bytes)
        {
            for (uint8_t byte : bytes) {
                write(byte, 8);
            }
        }

        const vector<uint8_t>& data() const { return m_data; }

    private:
        vector<uint8_t> m_data;
        size_t m_bit_count = 0;
};
}

FaadDecoder::FaadDecoder() :
    m_data_len(0),
    m_fd(nullptr),
    m_initialised(false)
{
}

FaadDecoder& FaadDecoder::operator=(FaadDecoder&& other)
{
    m_data_len = other.m_data_len;
    m_fd = other.m_fd;
    other.m_fd = nullptr;
    m_initialised = other.m_initialised;
    other.m_initialised = false;

    return *this;
}

FaadDecoder::FaadDecoder(FaadDecoder&& other)
{
    m_data_len = other.m_data_len;
    m_fd = other.m_fd;
    other.m_fd = nullptr;
    m_initialised = other.m_initialised;
    other.m_initialised = false;
}

FaadDecoder::~FaadDecoder()
{
    if (m_fd) {
        fclose(m_fd);
    }
}


void FaadDecoder::open(string filename, bool ps_flag, bool aac_channel_mode,
        bool dac_rate, bool sbr_flag, int mpeg_surround_config)
{
    m_filename             = filename;
    m_ps_flag              = ps_flag;
    m_aac_channel_mode     = aac_channel_mode;
    m_dac_rate             = dac_rate;
    m_sbr_flag             = sbr_flag;
    m_mpeg_surround_config = mpeg_surround_config;
}

bool FaadDecoder::decode(vector<vector<uint8_t> > aus)
{
    for (size_t au_ix = 0; au_ix < aus.size(); au_ix++) {

        vector<uint8_t>& au = aus[au_ix];

        if (m_fd == nullptr and not m_filename.empty()) {
            stringstream ss;
            ss << m_filename << ".aac";
            m_fd = fopen(ss.str().c_str(), "wb");
            if (m_fd == nullptr) {
                perror("Failed to open LOAS output file");
            }
        }

        if (m_fd != nullptr and not write_latm_frame(au)) {
            return false;
        }

        NeAACDecFrameInfo hInfo;
        int16_t* outBuffer;

        if (!m_initialised) {
            /* AudioSpecificConfig structure (the only way to select 960 transform here!)
             *
             *  00010 = AudioObjectType 2 (AAC LC)
             *  xxxx  = (core) sample rate index
             *  xxxx  = (core) channel config
             *  100   = GASpecificConfig with 960 transform
             *
             * SBR: implicit signaling sufficient - libfaad2 automatically assumes SBR on sample rates <= 24 kHz
             * => explicit signaling works, too, but is not necessary here
             *
             * PS:  implicit signaling sufficient - libfaad2 therefore always uses stereo output (if PS support was enabled)
             * => explicit signaling not possible, as libfaad2 does not support AudioObjectType 29 (PS)
             */

            int core_sr_index = m_dac_rate ? (m_sbr_flag ? 6 : 3) : (m_sbr_flag ? 8 : 5);   // 24/48/16/32 kHz
            int core_ch_config = get_aac_channel_configuration();
            if(core_ch_config == -1) {
                fprintf(stderr, "Unrecognized mpeg surround config (ignored): %d\n", m_mpeg_surround_config);
                return false;
            }

            uint8_t asc[2];
            asc[0] = 0b00010 << 3 | core_sr_index >> 1;
            asc[1] = (core_sr_index & 0x01) << 7 | core_ch_config << 3 | 0b100;


            long unsigned samplerate;
            unsigned char channels;

            long int init_result = NeAACDecInit2(m_faad_handle.decoder, asc, sizeof(asc), &samplerate, &channels);
            if(init_result != 0) {
                /* If some error initializing occured, skip the file */
                fprintf(stderr, "Error initializing decoder library: %s\n", NeAACDecGetErrorMessage(-init_result));
                NeAACDecClose(m_faad_handle.decoder);
                return false;
            }

            m_initialised = true;
        }

        outBuffer = (int16_t *)NeAACDecDecode(m_faad_handle.decoder, &hInfo, &au[0], au.size());
        assert(outBuffer != nullptr);

        m_sample_rate = hInfo.samplerate;
        m_channels    = hInfo.channels;
        size_t samples  = hInfo.samples;

#if 0
        fprintf(stderr, "bytes consumed %d\n", (int)(hInfo.bytesconsumed));
        fprintf(stderr, "samplerate = %d, samples = %zu, channels = %d,"
                " error = %d, sbr = %d\n", m_sample_rate, samples,
                m_channels, hInfo.error, hInfo.sbr);
        fprintf(stderr, "header = %d\n", hInfo.header_type);
#endif

        if (hInfo.error != 0) {
            fprintf(stderr, "FAAD Warning: %s\n",
                    faacDecGetErrorMessage(hInfo.error));
            return false;
        }

        if (samples) {
            if (m_channels != 1 and m_channels != 2) {
                fprintf(stderr, "Cannot handle %d channels\n", m_channels);
            }

            m_stats.peak_level_left = 0;
            m_stats.peak_level_right = 0;

            if (m_channels == 1) {
                int32_t sum_ampl = 0;
                for (size_t i = 0; i < samples; i ++) {
                    const int16_t ampl = abs(outBuffer[i]);
                    if (m_stats.peak_level_left < ampl) {
                        m_stats.peak_level_left = ampl;
                    }

                    sum_ampl += ampl;
                }
                m_stats.average_level_left = sum_ampl / samples;
            }
            else if (m_channels == 2) {
                assert((samples % 2) == 0);

                int32_t sum_left = 0;
                int32_t sum_right = 0;

                for (size_t i = 0; i < samples; i += 2) {
                    const int16_t ampl_left = abs(outBuffer[i]);
                    if (m_stats.peak_level_left < ampl_left) {
                        m_stats.peak_level_left = ampl_left;
                    }

                    sum_left += ampl_left;

                    const int16_t ampl_right = abs(outBuffer[i+1]);
                    if (m_stats.peak_level_right < ampl_right) {
                        m_stats.peak_level_right = ampl_right;
                    }

                    sum_right += ampl_right;
                }

                m_stats.average_level_left = sum_left / samples;
                m_stats.average_level_right = sum_right / samples;
            }

        }

    }
    return true;
}

bool FaadDecoder::write_latm_frame(const vector<uint8_t>& au)
{
    const int channel_config = m_aac_channel_mode ? 2 : 1;
    const int core_sr_index = m_dac_rate ? (m_sbr_flag ? 6 : 3) :
                                           (m_sbr_flag ? 8 : 5);
    const int output_sr_index = m_dac_rate ? 3 : 5;

    BitWriter element;
    element.write(0, 1); // useSameStreamMux
    element.write(0, 1); // audioMuxVersion
    element.write(1, 1); // allStreamsSameTimeFraming
    element.write(0, 6); // numSubFrames
    element.write(0, 4); // numProgram
    element.write(0, 3); // numLayer

    if (m_sbr_flag) {
        element.write(5, 5); // audioObjectType: SBR
        element.write(core_sr_index, 4);
        element.write(channel_config, 4);
        element.write(output_sr_index, 4);
        element.write(2, 5); // extensionAudioObjectType: AAC-LC
        element.write(1, 1); // frameLengthFlag: 960 samples
        element.write(0, 1); // dependsOnCoreCoder
        element.write(0, 1); // extensionFlag
    }
    else {
        // AudioSpecificConfig: AAC-LC with the 960-sample DAB+ frame length.
        element.write(2, 5); // audioObjectType
        element.write(core_sr_index, 4);
        element.write(channel_config, 4);
        element.write(1, 1); // frameLengthFlag
        element.write(0, 1); // dependsOnCoreCoder
        element.write(0, 1); // extensionFlag
    }

    element.write(0, 3); // frameLengthType
    element.write(0xff, 8); // latmBufferFullness
    element.write(0, 1); // otherDataPresent
    element.write(0, 1); // crcCheckPresent

    size_t remaining = au.size();
    while (remaining >= 255) {
        element.write(255, 8);
        remaining -= 255;
    }
    element.write(remaining, 8);
    element.write_bytes(au);

    // LOAS carries the AudioMuxElement byte length in a 13-bit field.
    const vector<uint8_t>& payload = element.data();
    if (payload.size() > 0x1fff) {
        fprintf(stderr, "LATM frame exceeds LOAS length limit\n");
        return false;
    }

    const uint8_t header[] = {
        0x56,
        static_cast<uint8_t>(0xe0 | ((payload.size() >> 8) & 0x1f)),
        static_cast<uint8_t>(payload.size() & 0xff)
    };
    if (fwrite(header, sizeof(header), 1, m_fd) != 1 ||
            fwrite(payload.data(), payload.size(), 1, m_fd) != 1) {
        perror("Failed to write LOAS frame");
        return false;
    }

    return true;
}

audio_statistics_t FaadDecoder::get_audio_statistics(void) const
{
    return m_stats;
}

int FaadDecoder::get_aac_channel_configuration()
{
    switch(m_mpeg_surround_config) {
    case 0:     // no surround
        return m_aac_channel_mode ? 2 : 1;
    case 1:     // 5.1
        return 6;
    case 2:     // 7.1
        return 7;
    default:
        return -1;
    }
}


