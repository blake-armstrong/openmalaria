/* This file is part of OpenMalaria.
 * 
 * Copyright (C) 2005-2026 Swiss Tropical and Public Health Institute
 * Copyright (C) 2005-2015 Liverpool School Of Tropical Medicine
 * Copyright (C) 2020-2026 University of Basel
 * Copyright (C) 2025-2026 The Kids Research Institute Australia
 *
 * OpenMalaria is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#include "Global.h"
#include "util/errors.h"
#include "interventions/Interfaces.h"

#include <cmath>
#include <limits>
#include <bit>
#include <cstdint>
#include <format>
#include <cassert>
using namespace std;

namespace OM::util::checkpoint {

// Header test constants
const unsigned int HeaderMagic = 0x50434D4F; // "OMCP" in little-endian: OpenMalaria CheckPoint
const bool HeaderBool = true;
const unsigned char HeaderChar =
    0xA5; // binary: 10100101; don't care if char is signed as long as first bit is read and written correctly
const double HeaderNegZero = -0.0;
const double HeaderNan = numeric_limits<double>::quiet_NaN();

void validate_list_size(long length, long max) {
    if (length < 0 || length > max)
        throw CheckpointError(std::format("List length out of range: {}", length));
}

namespace {
bool same_bits(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }
}

/** @brief Binary checkpointing
     *
     * Writes value in direct binary (not suitible for pointers). Currently
     * machine dependent (don't transfer a checkpoint to another machine).
     */
//@{
template <class T> void binary_write(T x, ostream& stream) { stream.write(reinterpret_cast<char*>(&x), sizeof(x)); }
template <class T> void binary_read(T& x, istream& stream) {
    stream.read(reinterpret_cast<char*>(&x), sizeof(x));
    if (!stream || stream.gcount() != sizeof(x))
        throw CheckpointError("stream read error binary");
}
//@}

void static_checks() {
    static_assert(sizeof(char) == 1, "sizeof(char) == 1");
    static_assert(sizeof(short int) == 2, "sizeof(short int) == 2");
    static_assert(sizeof(int) == 4, "sizeof(int) == 4");
    static_assert(sizeof(float) == 4, "sizeof(float) == 4");
    static_assert(sizeof(double) == 8, "sizeof(double) == 8");
}

void header(ostream& stream) {
    static_checks();

    binary_write(HeaderMagic, stream);
    binary_write(HeaderBool, stream);
    binary_write(HeaderChar, stream);
    binary_write(HeaderNegZero, stream);
    binary_write(HeaderNan, stream);
}
void header(istream& stream) {
    static_checks();
    unsigned int bom = 0;
    bool b = false;
    unsigned char c = 0;
    double n0 = NAN;
    double nan = NAN;

    binary_read(bom, stream);
    binary_read(b, stream);
    binary_read(c, stream);
    binary_read(n0, stream);
    binary_read(nan, stream);

    // Check. Use binary check for doubles since it's not the same as numeric ==
    if (bom != HeaderMagic || b != HeaderBool || c != HeaderChar || !same_bits(n0, HeaderNegZero) ||
        !same_bits(nan, HeaderNan))
        throw CheckpointError("invalid header");
}

///@brief Operator& for simple data-types
//@{
void operator&(bool x, ostream& stream) { binary_write(x, stream); }
void operator&(bool& x, istream& stream) { binary_read(x, stream); }

void operator&(signed char x, ostream& stream) { binary_write(x, stream); }
void operator&(signed char& x, istream& stream) { binary_read(x, stream); }

void operator&(short x, ostream& stream) { binary_write(x, stream); }
void operator&(short& x, istream& stream) { binary_read(x, stream); }

void operator&(int x, ostream& stream) { binary_write(x, stream); }
void operator&(int& x, istream& stream) { binary_read(x, stream); }

void operator&(long x, ostream& stream) { binary_write(x, stream); }
void operator&(long& x, istream& stream) { binary_read(x, stream); }

void operator&(long long x, ostream& stream) { binary_write(x, stream); }
void operator&(long long& x, istream& stream) { binary_read(x, stream); }

void operator&(unsigned char x, ostream& stream) { binary_write(x, stream); }
void operator&(unsigned char& x, istream& stream) { binary_read(x, stream); }

void operator&(unsigned short x, ostream& stream) { binary_write(x, stream); }
void operator&(unsigned short& x, istream& stream) { binary_read(x, stream); }

void operator&(unsigned int x, ostream& stream) { binary_write(x, stream); }
void operator&(unsigned int& x, istream& stream) { binary_read(x, stream); }

void operator&(unsigned long x, ostream& stream) { binary_write(x, stream); }
void operator&(unsigned long& x, istream& stream) { binary_read(x, stream); }

void operator&(unsigned long long x, ostream& stream) { binary_write(x, stream); }
void operator&(unsigned long long& x, istream& stream) { binary_read(x, stream); }

void operator&(float x, ostream& stream) { binary_write(x, stream); }
void operator&(float& x, istream& stream) { binary_read(x, stream); }

void operator&(double x, ostream& stream) { binary_write(x, stream); }
void operator&(double& x, istream& stream) { binary_read(x, stream); }

void operator&(long double x, ostream& stream) { binary_write(x, stream); }
void operator&(long double& x, istream& stream) { binary_read(x, stream); }
//@}

// string
void operator&(const string& x, ostream& stream) {
    x.length() & stream;
    stream.write(x.c_str(), static_cast<streamsize>(x.length()));
}
void operator&(string& x, istream& stream) {
    size_t len = 0;
    len & stream;
    validate_list_size(static_cast<long>(len));
    x.resize(len);
    stream.read(x.data(), static_cast<streamsize>(x.length()));
    if (!stream || stream.gcount() != static_cast<streamsize>(len))
        throw CheckpointError("stream read error string");
}

void operator&(const set<interventions::ComponentId>& x, ostream& stream) {
    x.size() & stream;
    for (auto it : x)
        it & stream;
}
void operator&(set<interventions::ComponentId>& x, istream& stream) {
    size_t len = 0;
    len & stream;
    validate_list_size(static_cast<long>(len));
    for (size_t i = 0; i < len; ++i) {
        const interventions::ComponentId id(stream);
        x.insert(id);
    }
}

// map<S,T> — template doesn't work on gcc
void operator&(const map<string, double>& x, ostream& stream) {
    x.size() & stream;
    for (const auto& pos : x) {
        pos.first & stream;
        pos.second & stream;
    }
}
void operator&(map<string, double>& x, istream& stream) {
    size_t l = 0;
    l & stream;
    validate_list_size(static_cast<long>(l));
    x.clear();
    auto pos = x.begin();
    for (size_t i = 0; i < l; ++i) {
        string s;
        double t = NAN;
        s & stream;
        t & stream;
        pos = x.insert(pos, make_pair(s, t));
    }
}

void operator&(const map<double, double>& x, ostream& stream) {
    x.size() & stream;
    for (auto pos : x) {
        pos.first & stream;
        pos.second & stream;
    }
}
void operator&(map<double, double>& x, istream& stream) {
    size_t l = 0;
    l & stream;
    validate_list_size(static_cast<long>(l));
    x.clear();
    auto pos = x.begin();
    for (size_t i = 0; i < l; ++i) {
        double s = NAN, t = NAN;
        s & stream;
        t & stream;
        pos = x.insert(pos, make_pair(s, t));
    }
}

void operator&(const map<interventions::ComponentId, SimTime>& x, ostream& stream) {
    x.size() & stream;
    for (auto pos : x) {
        pos.first & stream;
        pos.second & stream;
    }
}
void operator&(map<interventions::ComponentId, SimTime>& x, istream& stream) {
    size_t l = 0;
    l & stream;
    validate_list_size(static_cast<long>(l));
    x.clear();
    auto pos = x.begin();
    for (size_t i = 0; i < l; ++i) {
        const interventions::ComponentId s(stream);
        SimTime t = Sim::never();
        t & stream;
        pos = x.insert(pos, make_pair(s, t));
    }
}

void operator&(const multimap<double, double>& x, ostream& stream) {
    x.size() & stream;
    for (auto pos : x) {
        pos.first & stream;
        pos.second & stream;
    }
}
void operator&(multimap<double, double>& x, istream& stream) {
    size_t l = 0;
    l & stream;
    validate_list_size(static_cast<long>(l));
    x.clear();
    auto pos = x.begin();
    for (size_t i = 0; i < l; ++i) {
        double s = NAN, t = NAN;
        s & stream;
        t & stream;
        pos = x.insert(pos, make_pair(s, t));
    }
    assert(x.size() == l);
}

}
