//! Instance-owned survey monitoring runtime (`MonitoringState`)
//! (`model/mon/Monitoring.cpp`, `model/mon/init.cpp`).

use std::collections::BTreeSet;

use om_core::unit_parse::parse_date;
use om_core::{SIM_FUTURE, SIM_NEVER, SimClock, SimTime};
use om_schema::Scenario;
use om_schema::entomology::EntomologyBackend;
use serde::{Deserialize, Serialize};

use crate::cohorts::{
    CohortRegistry, ComponentId, DeployMethod, HostMonCtx, MonAgeGroups, SurveyDate,
    read_survey_dates,
};
use crate::error::MonError;
use crate::measures::{
    Measure, OutMeasure, dim, find_out_measure, is_obsolete_measure, is_valid_condition,
};
use crate::stores::{Condition, MeasureStore, ReportVec};

/// Instance-owned survey monitoring runtime replacing static `OM::mon::internal::runtime`.
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct MonitoringState {
    pub(crate) is_init: bool,
    pub(crate) survey_index: usize,
    pub(crate) surv_num_event: Option<usize>,
    pub(crate) n_surveys: usize,
    pub(crate) report_imr: i32,
    pub(crate) survey_only_new_ep: bool,
    pub(crate) last_survey_unreported_warning: bool,
    pub(crate) conditions: Vec<Condition>,
    pub(crate) survey_dates: Vec<SurveyDate>,
    pub age_groups: MonAgeGroups,
    pub cohorts: CohortRegistry,
    pub(crate) stores: Vec<MeasureStore>,
    pub(crate) stores_by_measure: Vec<Vec<usize>>,
}

impl MonitoringState {
    /// Initialises `clock`'s `start_date`/`end_date`, survey schedule, age brackets, and measure stores.
    pub fn new(
        clock: &mut SimClock,
        scenario: &Scenario,
        n_genotypes: usize,
        mon_diag_allows_fp: bool,
    ) -> Result<Self, MonError> {
        let mon = &scenario.monitoring;
        if let Some(raw_start) = &mon.start_date {
            let parsed = parse_date(clock, raw_start)
                .map_err(|e| MonError::Scenario(format!("monitoring/startDate: {e}")))?;
            if parsed == SIM_NEVER {
                return Err(MonError::Scenario(
                    "monitoring/startDate: invalid format (expected YYYY-MM-DD)".into(),
                ));
            }
            clock.set_start_date(parsed);
        } else {
            clock.set_start_date(0);
        }

        let (survey_dates, n_surveys, final_date, warn_unreported) = read_survey_dates(clock, mon)?;
        clock.set_end_date(final_date);
        let age_groups = MonAgeGroups::new(clock, mon)?;
        let cohorts = CohortRegistry::with_count(mon.cohorts.len());

        let mut state = Self {
            is_init: false,
            survey_index: 0,
            surv_num_event: None,
            n_surveys,
            report_imr: -1,
            survey_only_new_ep: mon.survey_options.only_new_episode,
            last_survey_unreported_warning: warn_unreported,
            conditions: Vec::new(),
            survey_dates,
            age_groups,
            cohorts,
            stores: Vec::new(),
            stores_by_measure: vec![Vec::new(); Measure::COUNT],
        };
        state.init_reporting(scenario, n_genotypes, mon_diag_allows_fp)?;
        Ok(state)
    }

    fn init_reporting(
        &mut self,
        scenario: &Scenario,
        n_genotypes: usize,
        mon_diag_allows_fp: bool,
    ) -> Result<(), MonError> {
        let mut reported = Vec::new();
        let mut out_ids = BTreeSet::new();
        for opt in &scenario.monitoring.survey_options.options {
            if !opt.value {
                continue;
            }
            let Some(mut om) = find_out_measure(&opt.name) else {
                let kind = if is_obsolete_measure(&opt.name) { "obsolete" } else { "unrecognised" };
                return Err(MonError::Scenario(format!("{kind} survey option: {}", opt.name)));
            };
            if matches!(om.measure, Measure::SumlogDens | Measure::LogDensByGenotype)
                && mon_diag_allows_fp
            {
                return Err(MonError::Scenario(format!(
                    "measure {} may not be used when monitoring diagnostic sensitivity < 1",
                    opt.name
                )));
            }
            let mut apply_cat = |flag: u8, val: Option<bool>, label: &str| -> Result<(), MonError> {
                let Some(enabled) = val else { return Ok(()) };
                if enabled && (om.dims & flag) == 0 {
                    return Err(MonError::Scenario(format!(
                        "measure {} does not support categorisation by {label}",
                        opt.name
                    )));
                }
                if !enabled {
                    om.dims &= !flag;
                }
                Ok(())
            };
            apply_cat(dim::AGE, opt.by_age, "age group")?;
            apply_cat(dim::COHORT, opt.by_cohort, "cohort")?;
            apply_cat(dim::SPECIES, opt.by_species, "species")?;
            apply_cat(dim::GENOTYPE, opt.by_genotype, "genotype")?;
            apply_cat(dim::DRUG, opt.by_drug_type, "drug type")?;

            if let Some(custom_id) = opt.output_number {
                om.out_id = custom_id;
            }
            if om.out_id < 0 {
                return Err(MonError::Scenario("monitoring output number must not be negative".into()));
            }
            if !out_ids.insert(om.out_id) {
                return Err(MonError::Scenario(format!(
                    "monitoring output number {} used more than once",
                    om.out_id
                )));
            }
            if om.measure == Measure::AllCauseImr {
                self.report_imr = om.out_id;
                continue;
            }
            reported.push(om);
        }

        reported.sort_by_key(|om| om.out_id);
        let n_species = match &scenario.entomology.backend {
            EntomologyBackend::Vector(v) => v.anopheles.len().max(1),
            EntomologyBackend::NonVector(_) => 1,
        };
        let n_drugs = scenario.pharmacology.as_ref().map_or(1, |p| p.drugs.len().max(1));
        for om in reported {
            self.add_store(om, n_species, n_genotypes.max(1), n_drugs, false);
        }
        Ok(())
    }

    fn add_store(&mut self, mut om: OutMeasure, n_sp: usize, n_g: usize, n_d: usize, uncat: bool) {
        if uncat {
            om.out_id = -1;
        }
        let dim_len = |flag: u8, n: usize| if !uncat && (om.dims & flag) != 0 { n } else { 1 };
        let (n_ages, n_cohorts) = (
            dim_len(dim::AGE, self.age_groups.len()),
            dim_len(dim::COHORT, self.cohorts.n_cohorts()),
        );
        let (n_species, n_genotypes, n_drugs) = (
            dim_len(dim::SPECIES, n_sp),
            dim_len(dim::GENOTYPE, n_g),
            dim_len(dim::DRUG, n_d),
        );
        let count = n_ages * n_cohorts * n_species * n_genotypes * n_drugs * self.n_surveys;
        let reports = if om.is_double {
            ReportVec::Double(vec![0.0; count])
        } else {
            ReportVec::Int(vec![0; count])
        };
        let idx = self.stores.len();
        self.stores.push(MeasureStore {
            output: om,
            n_ages,
            n_cohorts,
            n_species,
            n_genotypes,
            n_drugs,
            reports,
        });
        self.stores_by_measure[om.measure.idx()].push(idx);
    }

    /// Returns `true` if `SurveyOptions` set `onlyNewEpisode="true"`.
    #[inline]
    #[must_use]
    pub const fn survey_only_new_episode(&self) -> bool {
        self.survey_only_new_ep
    }

    /// Returns `true` if the final `<surveyTime>` had `reported="false"`.
    #[inline]
    #[must_use]
    pub const fn last_survey_unreported_warning(&self) -> bool {
        self.last_survey_unreported_warning
    }

    /// Returns `true` if at least one store is allocated for `measure` (`mon::isUsed`).
    #[inline]
    #[must_use]
    pub fn is_used(&self, measure: Measure) -> bool {
        !self.stores_by_measure[measure.idx()].is_empty()
    }

    /// Active event survey index (`mon::eventSurveyNumber()`).
    #[inline]
    #[must_use]
    pub const fn event_survey_number(&self) -> Option<usize> {
        self.surv_num_event
    }

    /// Active stat survey index (`mon::statSurveyNumber()`).
    #[inline]
    #[must_use]
    pub fn stat_survey_number(&self) -> Option<usize> {
        if self.is_init && self.survey_index < self.survey_dates.len() {
            self.survey_dates[self.survey_index].num
        } else {
            None
        }
    }

    /// Matches `mon::isReported()`: `true` before `init_main_sim()` OR when `stat_survey_number().is_some()`.
    #[inline]
    #[must_use]
    pub fn is_reported(&self) -> bool {
        !self.is_init || self.stat_survey_number().is_some()
    }

    /// Date of the next scheduled survey, or `SIM_FUTURE` outside main phase (`mon::nextSurveyDate()`).
    #[inline]
    #[must_use]
    pub fn next_survey_date(&self) -> SimTime {
        if self.is_init && self.survey_index < self.survey_dates.len() {
            self.survey_dates[self.survey_index].date
        } else {
            SIM_FUTURE
        }
    }

    /// Activates survey reporting at the start of the main simulation phase (`mon::initMainSim`).
    pub fn init_main_sim(&mut self) {
        self.survey_index = 0;
        self.is_init = true;
        self.update_survey_numbers();
    }

    /// Evaluates deployment conditions and advances `survey_index` (`mon::concludeSurvey`).
    pub fn conclude_survey(&mut self) {
        if let Some(survey) = self.stat_survey_number() {
            for i in 0..self.conditions.len() {
                let val = self.survey_sum(self.conditions[i].measure, survey);
                let cond = &mut self.conditions[i];
                cond.value = val >= cond.min && val <= cond.max;
            }
        }
        self.survey_index += 1;
        self.update_survey_numbers();
    }

    fn update_survey_numbers(&mut self) {
        self.surv_num_event = self.survey_dates[self.survey_index..].iter().find_map(|s| s.num);
    }

    /// Registers a deployment `<condition>` and ensures a backing `MeasureStore` exists (`setupCondition`).
    pub fn setup_condition(
        &mut self,
        measure_name: &str,
        min_val: f64,
        max_val: f64,
        initial_state: bool,
    ) -> Result<usize, MonError> {
        let Some(om) = find_out_measure(measure_name) else {
            return Err(MonError::Scenario(format!("unrecognised measure: {measure_name}")));
        };
        if !is_valid_condition(om.measure) {
            return Err(MonError::Scenario(format!(
                "cannot use measure {measure_name} as condition of deployment"
            )));
        }
        if self.stores_by_measure[om.measure.idx()].is_empty() {
            self.add_store(om, 1, 1, 1, true);
        }
        let key = self.conditions.len();
        self.conditions.push(Condition {
            value: initial_state,
            measure: om.measure,
            min: min_val,
            max: max_val,
        });
        Ok(key)
    }

    /// Evaluates the cached state of a deployment `<condition>` (`checkCondition`).
    #[inline]
    #[must_use]
    pub fn check_condition(&self, key: usize) -> bool {
        self.conditions[key].value
    }

    /// Sums all cells (including overflow age bin `K`) of the first store for `measure` at `survey`.
    #[must_use]
    pub fn survey_sum(&self, measure: Measure, survey: usize) -> f64 {
        let store = &self.stores[self.stores_by_measure[measure.idx()][0]];
        let (begin, end) = (survey * store.size(), (survey + 1) * store.size());
        match &store.reports {
            ReportVec::Int(v) => v[begin..end].iter().map(|&x| f64::from(x)).sum(),
            ReportVec::Double(v) => v[begin..end].iter().copied().sum(),
        }
    }

    #[inline]
    #[allow(clippy::too_many_arguments)]
    fn record_value(
        &mut self,
        measure: Measure,
        survey: Option<usize>,
        age: usize,
        cohort: u32,
        species: usize,
        genotype: usize,
        drug: usize,
        val: f64,
        out_id_filter: Option<i32>,
    ) {
        let Some(surv) = survey else { return };
        for &idx in &self.stores_by_measure[measure.idx()] {
            let store = &mut self.stores[idx];
            if let Some(fid) = out_id_filter
                && fid != 0
                && store.output.out_id != fid
            {
                continue;
            }
            let cell =
                surv * store.size() + store.index(age, cohort as usize, species, genotype, drug);
            match &mut store.reports {
                ReportVec::Int(v) => v[cell] += val as i32,
                ReportVec::Double(v) => v[cell] += val,
            }
        }
    }

    /// Records a population/vector statistic to `stat_survey_number()`.
    #[inline]
    pub fn record_stat(&mut self, measure: Measure, val: f64, species: usize, genotype: usize) {
        self.record_value(measure, self.stat_survey_number(), 0, 0, species, genotype, 0, val, None);
    }

    /// Records a per-host statistic to `stat_survey_number()`.
    #[inline]
    pub fn record_host_stat(
        &mut self,
        measure: Measure,
        host: HostMonCtx,
        val: f64,
        species: usize,
        genotype: usize,
        drug: usize,
    ) {
        let surv = self.stat_survey_number();
        self.record_value(measure, surv, host.age_group, host.cohort_set, species, genotype, drug, val, None);
    }

    /// Records `+1` event to an explicit `survey` (`Episode::report`).
    #[inline]
    pub fn record_event_at(
        &mut self,
        measure: Measure,
        survey: Option<usize>,
        age_group: usize,
        cohort_set: u32,
    ) {
        self.record_value(measure, survey, age_group, cohort_set, 0, 0, 0, 1.0, None);
    }

    /// Records a per-host event to `event_survey_number()`.
    #[inline]
    pub fn record_host_event(
        &mut self,
        measure: Measure,
        host: HostMonCtx,
        val: f64,
        out_id_filter: Option<i32>,
    ) {
        let surv = self.event_survey_number();
        self.record_value(measure, surv, host.age_group, host.cohort_set, 0, 0, 0, val, out_id_filter);
    }

    /// Records an intervention deployment event (`recordDeploy`).
    #[inline]
    pub fn record_deploy(
        &mut self,
        timed_measure: Measure,
        cts_measure: Measure,
        host: HostMonCtx,
        method: DeployMethod,
        val: f64,
    ) {
        let selected = match method {
            DeployMethod::Timed => timed_measure,
            DeployMethod::Cts => cts_measure,
            DeployMethod::Treat => Measure::NTreatDeployments,
        };
        self.record_host_event(selected, host, val, None);
    }

    /// Resolves `<cohorts><subPop>` IDs once intervention components exist (`initCohorts`).
    pub fn init_cohorts<F>(&mut self, scenario: &Scenario, resolve: F) -> Result<(), MonError>
    where
        F: FnMut(&str) -> Result<ComponentId, MonError>,
    {
        self.cohorts.init_cohorts(&scenario.monitoring, resolve)
    }
}
