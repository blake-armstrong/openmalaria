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

// Utility for unittests, which is granted "friend" access where necessary in the model.

#ifndef Hmod_UnittestUtil
#define Hmod_UnittestUtil

#include "Global.h"
#include "util/CommandLine.h"
#include "util/ModelOptions.h"

#include <cxxtest/TestSuite.h>

#include "Clinical/ClinicalModel.h"
#include "Host/Human.h"
#include "PkPd/LSTMModel.h"
#include "PkPd/PkPdParams.h"
#include "Host/WithinHost/WHInterface.h"
#include "Host/WithinHost/Infection/Infection.h"
#include "Host/WithinHost/WHFalciparum.h"
#include "Host/WithinHost/WithinHostModel.h"
#include "Host/WithinHost/Infection/MolineauxInfection.h"
#include "Host/WithinHost/Genotypes.h"
#include "Host/WithinHost/Diagnostic.h"
#include "interventions/InterventionManager.h"
#include "mon/Monitoring.h"

#include "schema/scenario.h"

using namespace OM;
using namespace WithinHost;

namespace xml_helpers {
/// Construct a helper for setting PK parameters (1-compartment model)
///@param Vd Volume of distribution (l/kg)
///@param negl_conc Negligible concentration of drug (mg/l)
///@param hl Half-life of drug concentration (days)
struct PK1Chl {
    PK1Chl(double Vd, double negl_conc, double hl) : Vd(Vd), hl(hl), negl_conc(negl_conc) {}
    double Vd, hl, negl_conc;
};
/// Construct a helper for setting PK parameters (1-compartment model)
///@param Vd Volume of distribution (l/kg)
///@param negl_conc Negligible concentration of drug (mg/l)
///@param k Elimination rate of drug (days^-1)
///@param m_exponent
struct PK1C {
    PK1C(double Vd, double negl_conc, double k, double m_exponent)
        : Vd(Vd), negl_conc(negl_conc), k(k), me(m_exponent) {}
    double Vd, negl_conc, k, me;
};
/// Construct a helper for setting PK parameters (1-compartment plus conversion)
///@param Vd Volume of distribution (l/kg)
///@param negl_conc Negligible concentration of drug (mg/l)
///@param k Direct elimination rate of drug (days^-1)
///@param m_exponent
///@param k_a Absorbtion rate
///@param metabolite Abbreviation of metabolite drug
///@param conv Conversion rate of drug (mg/l)
///@param mwr Molecular weight ratio (metabolite weight / parent weight)
struct PKConv {
    PKConv(double Vd, double negl_conc, double k, double m_exponent, double k_a, const char* metabolite, double conv,
           double mwr)
        : Vd(Vd), negl_conc(negl_conc), k(k), me(m_exponent), ka(k_a), met(metabolite), conv(conv), mwr(mwr) {}
    double Vd, negl_conc, k, me, ka;
    const char* met;
    double conv, mwr;
};
/// Construct a helper for setting PK parameters (2-compartment model)
///@param Vd Volume of distribution (l/kg)
///@param negl_conc Negligible concentration of drug (mg/l)
///@param k Elimination rate of drug (days^-1)
///@param m_exponent
///@param ka Absorbtion rate from gut
///@param k12 Absorbtion rate parameter k12
///@param k21 Absorbtion rate parameter k21
struct PK2C {
    PK2C(double Vd, double negl_conc, double k, double m_exponent, double ka, double k12, double k21)
        : Vd(Vd), negl_conc(negl_conc), k(k), me(m_exponent), ka(ka), k12(k12), k21(k21) {}
    double Vd, negl_conc, k, me, ka, k12, k21;
};
/// Construct a helper for setting PK parameters (2-compartment model)
///@param Vd Volume of distribution (l/kg)
///@param negl_conc Negligible concentration of drug (mg/l)
///@param k Elimination rate of drug (days^-1)
///@param m_exponent
///@param ka Absorbtion rate from gut
///@param k12 Absorbtion rate parameter k12
///@param k21 Absorbtion rate parameter k21
///@param k13 Absorbtion rate parameter k13
///@param k31 Absorbtion rate parameter k31
struct PK3C {
    PK3C(double Vd, double negl_conc, double k, double m_exponent, double ka, double k12, double k21, double k13,
         double k31)
        : Vd(Vd), negl_conc(negl_conc), k(k), me(m_exponent), ka(ka), k12(k12), k21(k21), k13(k13), k31(k31) {}
    double Vd, negl_conc, k, me, ka, k12, k21, k13, k31;
};
/// Construct a helper for setting PD parameters
///@param vmax Max killing rate
///@param ic50 IC50
///@param slope Slope (n)
struct PD {
    PD(double vmax, double ic50, double slope) : vmax(vmax), ic50(ic50), slope(slope) {}
    double vmax, ic50, slope;
};
/// Helper for constructing an XML element with parameters for some drug
///@param abbrev Drug name (CQ, PPQ, AR, etc)
///@param pk Helper struct with pharmaco-kinetic parameters
///@param pd Helper struct with pharmaco-dynamic parameters
scnXml::PKPDDrug drug(const char* abbrev, PK1Chl pk, PD pd) {
    scnXml::PK xPK(pk.negl_conc, pk.Vd);
    xPK.setHalf_life(pk.hl);
    scnXml::PD xPD;
    xPD.getPhenotype().push_back(scnXml::Phenotype(pd.vmax, pd.ic50, pd.slope));
    return scnXml::PKPDDrug(xPD, xPK, abbrev);
}
/// Helper for constructing an XML element with parameters for some drug
///@param abbrev Drug name (CQ, PPQ, AR, etc)
///@param pk Helper struct with pharmaco-kinetic parameters
///@param pd Helper struct with pharmaco-dynamic parameters
scnXml::PKPDDrug drug(const char* abbrev, PK1C pk, PD pd) {
    scnXml::PK xPK(pk.negl_conc, pk.Vd);
    xPK.setK(scnXml::SampledValueLN(pk.k));
    xPK.setM_exponent(pk.me);
    scnXml::PD xPD;
    xPD.getPhenotype().push_back(scnXml::Phenotype(pd.vmax, pd.ic50, pd.slope));
    return scnXml::PKPDDrug(xPD, xPK, abbrev);
}
/// Helper for constructing an XML element with parameters for some drug
///@param abbrev Drug name (CQ, PPQ, AR, etc)
///@param pk Helper struct with pharmaco-kinetic parameters
///@param pd Helper struct with pharmaco-dynamic parameters
scnXml::PKPDDrug drug(const char* abbrev, PKConv pk, PD pd, double IC50corr) {
    scnXml::PK xPK(pk.negl_conc, pk.Vd);
    xPK.setK(scnXml::SampledValueLN(pk.k));
    xPK.setM_exponent(pk.me);
    xPK.setK_a(scnXml::SampledValueLN(pk.ka));
    xPK.setConversion(scnXml::Conversion(pk.met, scnXml::SampledValueLN(pk.conv), pk.mwr, IC50corr));
    scnXml::PD xPD;
    xPD.getPhenotype().push_back(scnXml::Phenotype(pd.vmax, pd.ic50, pd.slope));
    return scnXml::PKPDDrug(xPD, xPK, abbrev);
}
/// Helper for constructing an XML element with parameters for some drug
///@param abbrev Drug name (CQ, PPQ, AR, etc)
///@param pk Helper struct with pharmaco-kinetic parameters
///@param pd Helper struct with pharmaco-dynamic parameters
scnXml::PKPDDrug drug(const char* abbrev, PK2C pk, PD pd) {
    scnXml::PK xPK(pk.negl_conc, pk.Vd);
    xPK.setK(scnXml::SampledValueLN(pk.k));
    xPK.setCompartment2(scnXml::Compartment2(scnXml::SampledValueLN(pk.k12), scnXml::SampledValueLN(pk.k21)));
    xPK.setM_exponent(pk.me);
    xPK.setK_a(scnXml::SampledValueLN(pk.ka));
    scnXml::PD xPD;
    xPD.getPhenotype().push_back(scnXml::Phenotype(pd.vmax, pd.ic50, pd.slope));
    return scnXml::PKPDDrug(xPD, xPK, abbrev);
}
/// Helper for constructing an XML element with parameters for some drug
///@param abbrev Drug name (CQ, PPQ, AR, etc)
///@param pk Helper struct with pharmaco-kinetic parameters
///@param pd Helper struct with pharmaco-dynamic parameters
scnXml::PKPDDrug drug(const char* abbrev, PK3C pk, PD pd) {
    scnXml::PK xPK(pk.negl_conc, pk.Vd);
    xPK.setK(scnXml::SampledValueLN(pk.k));
    xPK.setCompartment2(scnXml::Compartment2(scnXml::SampledValueLN(pk.k12), scnXml::SampledValueLN(pk.k21)));
    xPK.setCompartment3(scnXml::Compartment3(scnXml::SampledValueLN(pk.k13), scnXml::SampledValueLN(pk.k31)));
    xPK.setM_exponent(pk.me);
    xPK.setK_a(scnXml::SampledValueLN(pk.ka));
    scnXml::PD xPD;
    xPD.getPhenotype().push_back(scnXml::Phenotype(pd.vmax, pd.ic50, pd.slope));
    return scnXml::PKPDDrug(xPD, xPK, abbrev);
}
}

namespace dummyXML {
scnXml::DemogAgeGroup demAgeGroup(numeric_limits<double>::quiet_NaN() /* lower bound */);
scnXml::Demography demography(demAgeGroup, "dummy" /* name */, 0 /* pop size */, 90.0 /*max human age*/);

scnXml::MonitoringOptions survOpts;
scnXml::Surveys surveys;
scnXml::MonAgeGroup monAgeGroup(0.0 /* lower bound */);
scnXml::Monitoring monitoring(survOpts, surveys, monAgeGroup, "dummy" /* name */);

scnXml::Interventions interventions("dummy" /* name */);

scnXml::AgeGroupValues cfr, pSeq;
scnXml::HealthSystem healthSystem(cfr, pSeq);

scnXml::Entomology entomology("dummy" /* name */, "dummy" /* mode */);

scnXml::OptionSet modelOpts;
scnXml::Clinical modelClinical("dummy" /* HS memory */);
scnXml::AgeGroupValues modelHumanAvailMosq;
scnXml::Human modelHuman(modelHumanAvailMosq);
scnXml::ComputationParameters computationParams(0 /* iseed */);
scnXml::Parameters modelParams(0 /* interval*/, "dummy" /* latentP */);
scnXml::Model model(modelClinical, modelHuman, computationParams);

scnXml::Scenario scenario(demography, monitoring, interventions, healthSystem, entomology, model,
                          0 /* schema version */, "dummy" /* name */);
}

namespace unittest_options {
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables,bugprone-throwing-static-initialization)
util::CommandLineOptions command_line;
mon::MonitoringState monitoring;
util::ModelOptionFlags model_options;
WithinHost::WithinHostModel within_host_model;
Clinical::ClinicalParams clinical;
WithinHost::GenotypeRegistry genotypes;
WithinHost::DiagnosticRegistry diagnostics;
Transmission::PerHostParams per_host_params;
interventions::InterventionManager intervention_manager;
Host::InfectionIncidenceParams infection_incidence;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables,bugprone-throwing-static-initialization)
}

class UnittestUtil {
public:
    static Clock& clock() {
        static Clock instance;
        return instance;
    }

    static void initTime(int daysPerStep) {
        dummyXML::model.setModelOptions(dummyXML::modelOpts);
        dummyXML::modelParams.setInterval(daysPerStep);
        dummyXML::model.setParameters(dummyXML::modelParams);
        dummyXML::model.setComputationParameters(dummyXML::computationParams);
        dummyXML::scenario.setModel(dummyXML::model);
        dummyXML::surveys.setDetectionLimit(numeric_limits<double>::quiet_NaN());
        dummyXML::surveys.getSurveyTime().push_back(scnXml::SurveyTime("1t"));
        dummyXML::monitoring.setSurveys(dummyXML::surveys);
        dummyXML::scenario.setMonitoring(dummyXML::monitoring);
        util::ModelNameProvider modelNameProvider(dummyXML::scenario.getModel());
        Clock& clock = UnittestUtil::clock();
        clock.init(dummyXML::scenario, modelNameProvider, unittest_options::command_line, unittest_options::monitoring);

        // we could just use zero, but we may spot more errors by using some weird number
        clock.t0 = clock.from_years_n(83.2591);
        clock.t1 = clock.t0;
#ifndef NDEBUG
        clock.in_update =
            true; // may not always be correct but we're more interested in getting around this check than using it in unit tests
#endif
    }
    static void incrTime(SimTime incr) {
        //NOTE: for unit tests, we do not differentiate between t0 and t1
        Clock& clock = UnittestUtil::clock();
        clock.t0 = clock.t0 + incr;
        clock.t1 = clock.t0;
    }

    static const scnXml::Parameters& prepareParameters() {
        if (dummyXML::modelParams.getParameter().size() == 0) {
            dummyXML::modelParams.getParameter().push_back(scnXml::Parameter(15, 0.177378570987455));
            dummyXML::modelParams.getParameter().push_back(scnXml::Parameter(34, 4.7601));
            dummyXML::modelParams.getParameter().push_back(scnXml::Parameter(35, 0.5008));
            dummyXML::modelParams.getParameter().push_back(scnXml::Parameter(36, 2.2736));
            dummyXML::modelParams.getParameter().push_back(scnXml::Parameter(37, 0.2315));
        }
        return dummyXML::modelParams;
    }

    // Parameterise standard diagnostics
    static void setDiagnostics() {
        scnXml::Diagnostic microscopy("microscopy");
        scnXml::Stochastic microscopyParams(20, 0.75);
        microscopy.setStochastic(microscopyParams);
        scnXml::Diagnostic rdt("RDT");
        scnXml::Stochastic rdtParams(50, 0.942);
        rdt.setStochastic(rdtParams);
        scnXml::Diagnostics diagsElt;
        diagsElt.getDiagnostic().push_back(microscopy);
        diagsElt.getDiagnostic().push_back(rdt);
        dummyXML::model.setParameters(prepareParameters());
        Parameters parameters(dummyXML::model.getParameters(), util::ModelNameProvider(dummyXML::model),
                              unittest_options::command_line);
        dummyXML::scenario.setDiagnostics(diagsElt);
        dummyXML::surveys.setDetectionLimit(numeric_limits<double>::quiet_NaN());
        dummyXML::monitoring.setSurveys(dummyXML::surveys);
        dummyXML::scenario.setMonitoring(dummyXML::monitoring);
        unittest_options::diagnostics = WithinHost::DiagnosticRegistry(
            parameters, unittest_options::model_options, unittest_options::command_line, dummyXML::scenario);
    }

    static void PkPdSuiteSetup() {
        unittest_options::model_options.reset();
        unittest_options::genotypes.init_single();

        //Note: we fudge this call since it's not so easy to falsely initialize scenario element.
        //PkPdModel::init ();
        using namespace xml_helpers;

        // Drugs:
        scnXml::Drugs drugs;

        // Artemether (no conversion model)
        drugs.getDrug().push_back(drug("AR1", PK1C(17.4 /*Vd*/, 1e-17 /*negl_conc*/, 3.96 /*k*/, 0.0 /*m_exp*/),
                                       PD(27.6 /* vmax */, 0.0023 /* IC50 */, 4.0 /* slope */)));
        // Artemether plus conversion to DHA
        drugs.getDrug().push_back(drug("DHA_AR", PK1C(15 /*Vd*/, 1e-17 /*negl_conc*/, 44.15 /*k*/, 0.0 /*m_exp*/),
                                       PD(27.6 /* vmax */, 0.009 /* IC50 */, 4.0 /* slope */)));
        drugs.getDrug().push_back(
            drug("AR",
                 PKConv(46.6 /*Vd*/, 1e-17 /*negl_conc*/, 0 /*k*/, 0 /*m_exp*/, 23.98 /*absorption rate*/,
                        "DHA_AR" /*metabolite*/, 11.98 /*conversion rate*/, 0.9547587 /*mol. weight ratio*/),
                 PD(27.6 /* vmax */, 0.0023 /* IC50 */, 4.0 /* slope */), 1.0 /* IC50 correlation */));

        // Artesunate (no conversion model)
        drugs.getDrug().push_back(drug("AS1", PK1C(2.75 /*Vd*/, 1e-17 /*negl_conc*/, 16.6 /*k*/, 0.0 /*m_exp*/),
                                       PD(27.6 /* vmax */, 0.0016 /* IC50 */, 4.0 /* slope */)));
        // Artesunate plus conversion to DHA
        drugs.getDrug().push_back(drug("DHA_AS", PK1C(1.49 /*Vd*/, 1e-35 /*negl_conc*/, 25.4 /*k*/, 0.0 /*m_exp*/),
                                       PD(27.6 /* vmax */, 0.009 /* IC50 */, 4.0 /* slope */)));
        drugs.getDrug().push_back(
            drug("AS",
                 PKConv(7.1 /*Vd*/, 1e-45 /*negl_conc*/, 0 /*k*/, 0 /*m_exp*/, 252 /*absorption rate*/,
                        "DHA_AS" /*metabolite*/, 30.96 /*conversion rate*/, 0.741155 /*mol. weight ratio*/),
                 PD(27.6 /* vmax */, 0.0016 /* IC50 */, 4.0 /* slope */), 1.0 /* IC50 correlation */));

        // Dihydroartemisinin (when not a metabolite)
        drugs.getDrug().push_back(drug("DHA", PK1C(1.49 /*Vd*/, 1e-17 /*negl_conc*/, 19.8 /*k*/, 0.0 /*m_exp*/),
                                       PD(27.6 /* vmax */, 0.009 /* IC50 */, 4.0 /* slope */)));

        drugs.getDrug().push_back(drug("CQ", // Chloroquine
                                       PK1Chl(300 /*Vd*/, 0.00036 /*negl_conc*/, 30.006 /*hl*/),
                                       PD(3.45 /* vmax */, 0.02 /* IC50 */, 1.6 /* slope */)));
        drugs.getDrug().push_back(drug("LF", // Lumefantrine
                                       PK1C(21 /*Vd*/, 0.00032 /*negl_conc*/, 0.16 /*k*/, 0.0 /*m_exp*/),
                                       PD(3.45 /* vmax */, 0.032 /* IC50 */, 4.0 /* slope */)));
        drugs.getDrug().push_back(drug("MQ", // Mefloquine
                                       PK1Chl(20.8 /*Vd*/, 0.005 /*negl_conc*/, 13.078 /*hl*/),
                                       PD(3.45 /* vmax */, 0.027 /* IC50 */, 5.0 /* slope */)));

        drugs.getDrug().push_back(drug("PPQ", // Piperaquine, 1-compartment
                                       PK1C(150 /*Vd*/, 0.005 /*negl_conc*/, 0.03 /*k*/, 0.0 /*m_exp*/),
                                       PD(3.45 /* vmax */, 0.020831339 /* IC50 */, 6.0 /* slope */)));
        drugs.getDrug().push_back(drug("PPQ2", // Piperaquine, Hodel2013 model
                                       PK2C(173 /*Vd*/, 0.005 /*negl_conc*/, 0.2452253 /*k*/, 0.25 /*m_exp*/,
                                            11.16 /*k_a*/, 0.2014864 /*k12*/, 0.07870968 /*k21*/),
                                       PD(3.45 /* vmax */, 0.020831339 /* IC50 */, 6.0 /* slope */)));
        drugs.getDrug().push_back(
            drug("PPQ3", // Piperaquine, Tarning 2012 AAC
                 PK3C(57.5625 /*Vd*/, 0.005 /*negl_conc*/, 16.314788273615637 /*k*/, 1.0 /*m_exp*/, 3.4825 /*k_a*/,
                      1.854166666666667 /*k12*/, 1.1545945945945946 /*k21*/, 0.9027777777777778 /*k13*/,
                      0.07948639559767655 /*k31*/),
                 PD(3.45 /* vmax */, 0.020831339 /* IC50 */, 6.0 /* slope */)));

        pk_pd::PkPdParams& params = pk_pd_params();
        params.drugs = pk_pd::DrugRegistry(drugs, unittest_options::genotypes, unittest_options::command_line);

        // Treatments
        scnXml::PKPDSchedule sched1("sched1");
        sched1.getMedicate().push_back(scnXml::PKPDMedication("MQ", 6 /*mg*/, 0 /*hour*/));

        scnXml::PKPDSchedule sched2("sched2");
        sched2.getMedicate().push_back(scnXml::PKPDMedication("MQ", 2 /*mg*/, 0 /*hour*/));
        sched2.getMedicate().push_back(scnXml::PKPDMedication("MQ", 5 /*mg*/, 12 /*hour*/));

        // a very basic dosage table, so that we can test it does what's expected
        scnXml::PKPDDosages dosage1("dosage1");
        dosage1.getAge().push_back(scnXml::PKPDDosageRange(0 /*age lb*/, 1 /*mult*/));
        dosage1.getAge().push_back(scnXml::PKPDDosageRange(5 /*age lb*/, 5 /*mult*/));

        scnXml::Treatments treatments;
        treatments.getSchedule().push_back(sched1);
        treatments.getSchedule().push_back(sched2);
        treatments.getDosages().push_back(dosage1);
        params.courses = pk_pd::CourseRegistry(treatments, params.drugs);
    }

    static pk_pd::PkPdParams& pk_pd_params() { return unittest_options::within_host_model.common.pk_pd; }

    static SimTime infection_latent_p() { return Sim::from_days(15); }

    static void descriptive_infection_init() { unittest_options::model_options.reset(); }

    static void EmpiricalWHM_setup() {
        unittest_options::model_options.reset();
        unittest_options::model_options.set(util::EmpiricalWithinHostModel);
        unittest_options::within_host_model.kind = WithinHost::WithinHostModel::Kind::Common;
    }

    static WithinHost::MolineauxInfectionParams molineaux_whm_setup(const std::string& mode, bool repl_gamma) {
        unittest_options::model_options.reset();
        unittest_options::model_options.set(util::MolineauxWithinHostModel);
        unittest_options::within_host_model.kind = WithinHost::WithinHostModel::Kind::Common;
        if (mode == "original") {
        } else if (mode == "1st_max_gamma") {
            unittest_options::model_options.set(util::FirstLocalMaximumGamma);
        } else if (mode == "mean_dur_gamma") {
            unittest_options::model_options.set(util::MeanDurationGamma);
        } else if (mode == "1st_max_and_mean_dur_gamma") {
            unittest_options::model_options.set(util::FirstLocalMaximumGamma);
            unittest_options::model_options.set(util::MeanDurationGamma);
        } else if (mode == "pairwise") {
            unittest_options::model_options.set(util::MolineauxPairwiseSample);
        } else {
            ETS_ASSERT(false); // stop this test
        }
        if (repl_gamma) {
            unittest_options::model_options.set(util::ParasiteReplicationGamma);
        }

        // Set parameters; all of these were estimated externally from OpenMalaria
        dummyXML::model.setParameters(prepareParameters());
        Parameters parameters(dummyXML::model.getParameters(), util::ModelNameProvider(dummyXML::model),
                              unittest_options::command_line);

        // This sets up the model based on parameters and options
        return {parameters, unittest_options::model_options};
    }

    static void MosqLifeCycle_init() {
        unittest_options::model_options.reset();
        unittest_options::model_options.set(util::VectorLifeCycleModel);
    }

    static double getPrescribedMg(const pk_pd::LSTMModel& pkpd) {
        double r = 0.0;
        for (const pk_pd::MedicateData& md : pkpd.medicate_queue) {
            r += md.qty;
        }
        return r;
    }

    static std::vector<double> get_prescribed_times(const pk_pd::LSTMModel& pkpd) {
        std::vector<double> times;
        for (const pk_pd::MedicateData& md : pkpd.medicate_queue)
            times.push_back(md.time);
        return times;
    }

    static void medicate(LocalRng& rng, pk_pd::LSTMModel& pkpd, size_t typeIndex, double qty, double time) {
        pkpd.medicate_drug(rng, typeIndex, qty, time);
    }

    static void clearMedicateQueue(pk_pd::LSTMModel& pkpd) { pkpd.medicate_queue.clear(); }

    static unique_ptr<Host::Human> createHuman(SimTime dateOfBirth) {
        static util::MasterRngs master_rngs(0);
        unittest_options::within_host_model.falciparum.genotypes = &unittest_options::genotypes;
        unittest_options::within_host_model.falciparum.diagnostics = &unittest_options::diagnostics;
        unittest_options::within_host_model.falciparum.clock = &clock();
        return std::make_unique<Host::Human>(
            dateOfBirth,
            Host::HumanParams{.per_host = &unittest_options::per_host_params,
                              .infection_incidence = &unittest_options::infection_incidence,
                              .options = &unittest_options::model_options,
                              .within_host = &unittest_options::within_host_model,
                              .clinical = &unittest_options::clinical,
                              .interventions = &unittest_options::intervention_manager,
                              .monitoring = &unittest_options::monitoring,
                              .clock = &clock()},
            master_rngs.population);
    }
    // Set the WithinHost model used by the human, and return a pointer to it. Do not delete this!
    static WithinHost::WHInterface* setHumanWH(Host::Human& human, unique_ptr<WithinHost::WHInterface> wh) {
        human.within_host_model = std::move(wh);
        return &*human.within_host_model;
    }
};

#endif
