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

#ifndef HMOD_CONFIG_BOX
#define HMOD_CONFIG_BOX

#include <memory>
#include <utility>

namespace OM::config {

template <class T> class Box {
public:
    Box() : value(std::make_unique<T>()) {}
    Box(T v)
        : value(std::make_unique<T>(std::move(v))) {} // NOLINT(google-explicit-constructor,hicpp-explicit-conversions)
    Box(const Box& other) : value(std::make_unique<T>(*other)) {}
    Box(Box&& other) noexcept = default;
    Box& operator=(const Box& other) {
        if (this != &other)
            value = std::make_unique<T>(*other);
        return *this;
    }
    Box& operator=(Box&& other) noexcept = default;
    ~Box() = default;

    const T& operator*() const { return *value; }
    T& operator*() { return *value; }
    const T* operator->() const { return value.get(); }
    T* operator->() { return value.get(); }

    friend bool operator==(const Box& a, const Box& b) { return *a == *b; }

private:
    std::unique_ptr<T> value;
};

}

#endif
