//! CLI inspection formatters (`--print-model`, `--print-EIR`, `--print-interventions`,
//! `--print-survey-times`, `--print-genotypes`, `--sample-interpolations`).

use std::fmt::Write as _;

use om_core::OptionCode;
use om_monitoring::format_cpp_g6;

use crate::engine::SimulationEngine;

impl SimulationEngine {
    /// Formats `--print-model` output (`ModelOptions.cpp` non-default options + active parameters).
    #[must_use]
    pub fn format_model_details(&self) -> String {
        let mut out = String::new();
        let _ = writeln!(
            out,
            "Model interval: {} days ({} steps/year), max human age: {} days",
            self.clock.one_ts(),
            self.clock.steps_per_year(),
            self.clock.max_human_age()
        );
        out.push_str("Non-default model options:");
        let non_def = self.options.non_default_options();
        if non_def.is_empty() {
            out.push_str(" (none)\n");
        } else {
            out.push('\n');
            for (code, val) in non_def {
                let _ = writeln!(out, "\t{} = {val}", code.as_str());
            }
        }
        let _ = OptionCode::ALL;
        out
    }

    /// Formats `--print-EIR` output (`TransmissionModel` annual & per-step initialisation EIR).
    #[must_use]
    pub fn format_annual_eir(&self) -> String {
        let base = self.transmission.base();
        let mut out = String::from("Step\tInitialisation EIR\n");
        for (step, &val) in base.initialisation_eir.iter().enumerate() {
            let _ = write!(out, "{step}\t");
            format_cpp_g6(val, &mut out);
            out.push('\n');
        }
        out.push_str("Total annual EIR:\t");
        format_cpp_g6(base.annual_eir, &mut out);
        out.push('\n');
        out
    }

    /// Formats `--print-interventions` output (`InterventionManager::format_details`).
    #[must_use]
    pub fn format_interventions(&self) -> String {
        self.interventions.format_details()
    }

    /// Formats `--print-survey-times` output (`MonitoringState::format_survey_times_table`).
    #[must_use]
    pub fn format_survey_times(&self) -> String {
        self.mon.format_survey_times_table(&self.clock)
    }

    /// Formats `--print-genotypes` output (`GenotypeRegistry::format_genotypes_table`).
    #[must_use]
    pub fn format_genotypes(&self) -> String {
        self.genotypes.format_genotypes_table()
    }

    /// Formats `--sample-interpolations` table across `[0, max_human_age]` in 0.1-year steps.
    #[must_use]
    pub fn format_interpolations(&self) -> String {
        let mut out = String::from("age(yr)\trelAvailAge\tCFR\tpSequelaeInpatient\n");
        let max_yrs = om_core::in_years(self.clock.max_human_age());
        let n_pts = ((max_yrs * 10.0).round() as usize).max(1);
        for i in 0..=n_pts {
            let age = (i as f64) * 0.1;
            let _ = write!(out, "{age:.1}\t");
            format_cpp_g6(self.per_host_cfg.relative_availability_age(age), &mut out);
            out.push('\t');
            format_cpp_g6(self.clinical_cfg.case_fatality_rate.eval(age), &mut out);
            out.push('\t');
            format_cpp_g6(self.clinical_cfg.p_sequelae_inpatient.eval(age), &mut out);
            out.push('\n');
        }
        out
    }
}
