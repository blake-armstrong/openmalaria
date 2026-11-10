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

#ifndef H_OM_UNITTEST_LOG_CAPTURE
#define H_OM_UNITTEST_LOG_CAPTURE

#include "core/util/logging.h"

#include <string>
#include <utility>
#include <vector>

struct CapturedLog {
    std::vector<std::pair<OM::logging::Level, std::string>> messages;

    CapturedLog() {
        OM::logging::set_console(false);
        OM::logging::register_log_callback(
            [this](OM::logging::Level level, const std::string& message) { messages.emplace_back(level, message); });
    }
    CapturedLog(const CapturedLog&) = delete;
    CapturedLog& operator=(const CapturedLog&) = delete;
    CapturedLog(CapturedLog&&) = delete;
    CapturedLog& operator=(CapturedLog&&) = delete;
    ~CapturedLog() {
        OM::logging::clear_log_callbacks();
        OM::logging::set_level(OM::logging::CompiledLevel);
        OM::logging::set_console(true);
    }

    std::vector<std::string> texts() const {
        std::vector<std::string> out;
        out.reserve(messages.size());
        for (const auto& [level, message] : messages)
            out.push_back(message);
        return out;
    }
};

#endif
