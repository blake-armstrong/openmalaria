# CMake configuration for all code in this dir and below

# This file is part of OpenMalaria.
# 
# Copyright (C) 2005-2026 Swiss Tropical and Public Health Institute
# Copyright (C) 2005-2015 Liverpool School Of Tropical Medicine
# Copyright (C) 2020-2026 University of Basel
# Copyright (C) 2025-2026 The Kids Research Institute Australia
#
# OpenMalaria is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or (at
# your option) any later version.
# 
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# General Public License for more details.
# 
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.

# Configure this file
file(STRINGS ${CMAKE_SOURCE_DIR}/version.txt OM_VERSION)
# make sure version.h gets rebuilt everytime cmake is run
unset(${CMAKE_CURRENT_BINARY_DIR}/util/version.h CACHE)
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/util/version.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/util/version.h
    @ONLY
)

# Don't use aux_source_directory on . because we don't want to compile openMalaria.cpp in to the lib.
set (Model_CPP
  Clock.cpp
  Population.cpp
  PopulationAgeStructure.cpp
  checkpoint.cpp
  Simulation.cpp
  
  config/model_setup.cpp
  
  Host/Human.cpp
  Host/InfectionIncidenceModel.cpp
  Host/NeonatalMortality.cpp
  
  Clinical/ClinicalModel.cpp
  Clinical/EventScheduler.cpp
  Clinical/ESCaseManagement.cpp
  Clinical/CMDecisionTree.cpp
  Clinical/ImmediateOutcomes.cpp
  Clinical/Episode.cpp
  Clinical/DecisionTree5Day.cpp
  Clinical/CM5DayCommon.cpp
  
  PkPd/LSTMModel.cpp
  PkPd/Drug/LSTMDrug.cpp
  PkPd/Drug/LSTMDrugOneComp.cpp
  PkPd/Drug/LSTMDrugThreeComp.cpp
  PkPd/Drug/LSTMDrugConversion.cpp
  PkPd/Drug/LSTMDrugType.cpp
  PkPd/LSTMTreatments.cpp
  
  Transmission/VectorModel.cpp
  Transmission/PerHost.cpp
  Transmission/Anopheles/AnophelesModel.cpp
  Transmission/Anopheles/CalcNvO.cpp
  
  Host/WithinHost/WHInterface.cpp
  Host/WithinHost/WithinHostModel.cpp
  Host/WithinHost/WHFalciparum.cpp
  Host/WithinHost/WHVivax.cpp
  Host/WithinHost/CommonWithinHost.cpp
  Host/WithinHost/DescriptiveWithinHost.cpp
  Host/WithinHost/Genotypes.cpp
  Host/WithinHost/Infection/CommonInfection.cpp
  Host/WithinHost/Infection/CommonInfectionModel.cpp
  Host/WithinHost/Infection/DescriptiveInfection.cpp
  Host/WithinHost/Infection/DummyInfection.cpp
  Host/WithinHost/Infection/EmpiricalInfection.cpp
  Host/WithinHost/Infection/MolineauxInfection.cpp
  Host/WithinHost/Infection/PennyInfection.cpp
  Host/WithinHost/Pathogenesis/PathogenesisModel.cpp
  Host/WithinHost/Pathogenesis/Submodels.cpp
  Host/WithinHost/Diagnostic.cpp
  Host/WithinHost/Treatments.cpp
  
  mon/Monitoring.cpp
  mon/init.cpp
  mon/Continuous.cpp
  
  util/errors.cpp
  util/checkpoint.cpp
  util/ModelOptions.cpp
  util/CommandLine.cpp
  util/AgeGroupInterpolation.cpp
  util/sampler.cpp
  util/SpeciesIndexChecker.cpp
  util/UnitParse.cpp
  util/DecayFunction.cpp
  util/logging.cpp
  
  interventions/InterventionManager.cpp
  interventions/ITN.cpp
  interventions/IRS.cpp
  interventions/GVI.cpp
  interventions/Vaccine.cpp
)

set (IO_XML_CPP
  io/xml/age_group_values.cpp
  io/xml/decay_function.cpp
  io/xml/decision_tree.cpp
  io/xml/demography.cpp
  io/xml/entomology.cpp
  io/xml/health_system.cpp
  io/xml/interventions.cpp
  io/xml/model_setup.cpp
  io/xml/monitoring.cpp
  io/xml/pharmacology.cpp
  io/xml/sampled_value.cpp
  io/xml/scenario.cpp
  io/xml/vector_intervention.cpp
  io/xml/within_host.cpp
)

if (${OM_STREAM_VALIDATOR})
  list(APPEND Model_CPP util/StreamValidator.cpp)
endif (${OM_STREAM_VALIDATOR})
# Headers - only included so they show up in IDEs:
# This misses loads of headers. Fix if you care.
file (GLOB_RECURSE Model_H "${CMAKE_SOURCE_DIR}/model/*.h")


include_directories (SYSTEM
  ${GSL_INCLUDE_DIRS}
  ${Z_INCLUDE_DIRS}
  # ${SPIRIT_INCLUDE_DIRS}
  
  ${CMAKE_BINARY_DIR}/model
  ${CMAKE_SOURCE_DIR}/contrib
  # ${CMAKE_SOURCE_DIR}/contrib/floating_point_utilities_v3
)
include_directories (
  ${CMAKE_SOURCE_DIR}/model
)

add_library (model
  ${Model_CPP}
  ${Model_H}
  ${CMAKE_CURRENT_BINARY_DIR}/util/version.h
)

set (SPDLOG_USE_STD_FORMAT ON)
set (SPDLOG_INSTALL OFF)
set (SPDLOG_BUILD_EXAMPLE OFF)
om_dependency (spdlog VERSION 1.17.0 NO_FIND_PACKAGE
  URL https://github.com/gabime/spdlog/archive/refs/tags/v1.17.0.tar.gz
  SHA256 d8862955c6d74e5846b3f580b1605d2428b11d97a410d86e2fb13e857cd3a744
)
target_link_libraries (model PRIVATE spdlog::spdlog)
target_compile_definitions (model PUBLIC SPDLOG_ACTIVE_LEVEL=$<IF:$<CONFIG:Debug>,1,2>)

add_library (io_xml ${IO_XML_CPP})
target_include_directories (io_xml SYSTEM PRIVATE ${XSD_INCLUDE_DIRS} ${XERCESC_INCLUDE_DIRS})
target_include_directories (io_xml PRIVATE ${CMAKE_BINARY_DIR})
target_link_libraries (io_xml PUBLIC model PRIVATE schema)

if (MSVC)
  set_target_properties (model io_xml PROPERTIES
    LINK_FLAGS "${OM_LINK_FLAGS}"
    COMPILE_FLAGS "${OM_COMPILE_FLAGS}"
  )
endif (MSVC)
