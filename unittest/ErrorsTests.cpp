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

#include "core/util/errors.h"

#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <string>
#include <string_view>

namespace {

std::string streamed(const OM::util::TracedException& e) {
    std::ostringstream out;
    out << e;
    return out.str();
}

constexpr std::string_view Prefix = "Sorry, this feature hasn't been implemented by OpenMalaria yet: ";

}

TEST_CASE("an unimplemented_exception's message is the prefix and its own text", "[errors][F99]") {
    const OM::util::UnimplementedException longer("a long description of a missing feature");
    const OM::util::UnimplementedException shorter("short");
    CHECK(std::string(longer.message()) == std::string(Prefix) + "a long description of a missing feature");
    CHECK(std::string(shorter.message()) == std::string(Prefix) + "short");
}

TEST_CASE("each unimplemented_exception keeps its message after another's is read", "[errors][F93]") {
    const OM::util::UnimplementedException first("first");
    const OM::util::UnimplementedException second("second");
    const char* first_message = first.message();
    CHECK(std::string(second.message()) == std::string(Prefix) + "second");
    CHECK(std::string(first_message) == std::string(Prefix) + "first");
}

TEST_CASE("a copied or assigned traced exception keeps its message, code and call stack", "[errors][F121]") {
    const OM::util::TracedException original("original", "origin.cpp", 12, 70);
    const OM::util::TracedException copy(original); // NOLINT(performance-unnecessary-copy-initialization)
    OM::util::TracedException assigned("other", nullptr, 0);
    assigned = original;
    const auto check_same_as_original = [&original](const OM::util::TracedException& e) {
        CHECK(std::string(e.what()) == "original");
        CHECK(e.get_code() == 70);
        CHECK(streamed(e) == streamed(original));
    };
    check_same_as_original(copy);
    check_same_as_original(assigned);
    CHECK(streamed(original).starts_with("Call stack, starting from origin.cpp:12:\n"));
}

TEST_CASE("a call-stack frame shows its offset and demangled function", "[errors][F121]") {
    CHECK(OM::util::format_frame("./openMalaria(_ZN2OM4util3fooEv+0x1a) [0x5555]") == "+0x1a\tOM::util::foo()");
    CHECK(OM::util::format_frame("/lib/libc.so.6(__libc_start_main+0x80) [0x1]") == "+0x80\t__libc_start_main()");
    CHECK(OM::util::format_frame("./openMalaria(+0x1a) [0x5555]") == "+0x1a\t()");
    CHECK(OM::util::format_frame("[0x5555]") == "[0x5555]");
}
