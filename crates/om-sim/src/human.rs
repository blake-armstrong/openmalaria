//! Per-human individual state, heterogeneity sampling, survey summarization, and step updates
//! (`model/Host/Human.h`, `model/Host/Human.cpp`).

use std::collections::BTreeMap;

use om_clinical::{ClinicalConfig, ClinicalState, InfantMortality, NeonatalMortality};
use om_core::{ModelOptions, OptionCode, SimClock, SimTime, in_years};
use om_interventions::{
    IntervClinicalBridge, IntervExecCtx, IntervHost, IntervHostCore, RemoveAtIds,
};
use om_monitoring::{ComponentId, HostMonCtx, Measure, MonitoringState, SubPopRemoveKind};
use om_pkpd::DrugRegistry;
use om_rng::{LocalRng, MasterRng};
use om_transmission::{PerHostConfig, PerHostState, TransmissionModel};
use om_within_host::{
    Diagnostic, DiagnosticRegistry, GenotypeRegistry, IncidenceConfig, InfectionIncidenceState,
    PerHumanVaccine, VaccineRegistry, WithinHostConfig, WithinHostState,
};
use serde::{Deserialize, Serialize};

use crate::error::SimError;

/// Sampled host heterogeneity multipliers (`Human.cpp::HumanHet`).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct HumanHet {
    pub comorbidity_factor: f64,
    pub treatment_seeking_factor: f64,
    pub availability_factor: f64,
}

/// Samples birth heterogeneity multipliers preserving exact C++ `if` / `else if` RNG draw order
/// (`Human.cpp:53-107`).
pub fn het_sample(rng: &mut LocalRng, options: &ModelOptions) -> HumanHet {
    let mut het = HumanHet {
        comorbidity_factor: 1.0,
        treatment_seeking_factor: 1.0,
        availability_factor: 1.0,
    };
    if options.get(OptionCode::TransHet) {
        het.availability_factor = if rng.bernoulli(0.5) { 1.8 } else { 0.2 };
    }
    if options.get(OptionCode::ComorbHet) {
        het.comorbidity_factor = if rng.bernoulli(0.5) { 1.8 } else { 0.2 };
    }
    if options.get(OptionCode::TreatHet) {
        het.treatment_seeking_factor = if rng.bernoulli(0.5) { 1.8 } else { 0.2 };
    }
    if options.get(OptionCode::TransTreatHet) {
        het.treatment_seeking_factor = 0.2;
        het.availability_factor = 1.8;
        if rng.bernoulli(0.5) {
            het.treatment_seeking_factor = 1.8;
            het.availability_factor = 0.2;
        }
    } else if options.get(OptionCode::ComorbTreatHet) {
        if rng.bernoulli(0.5) {
            het.comorbidity_factor = 1.8;
            het.treatment_seeking_factor = 0.2;
        } else {
            het.comorbidity_factor = 0.2;
            het.treatment_seeking_factor = 1.8;
        }
    } else if options.get(OptionCode::ComorbTransHet) {
        het.availability_factor = 1.8;
        het.comorbidity_factor = 1.8;
        if rng.bernoulli(0.5) {
            het.availability_factor = 0.2;
            het.comorbidity_factor = 0.2;
        }
    } else if options.get(OptionCode::TripleHet) {
        het.availability_factor = 1.8;
        het.comorbidity_factor = 1.8;
        het.treatment_seeking_factor = 0.2;
        if rng.bernoulli(0.5) {
            het.availability_factor = 0.2;
            het.comorbidity_factor = 0.2;
            het.treatment_seeking_factor = 1.8;
        }
    }
    het
}

/// Reusable scratch vectors avoiding heap allocations inside [`Human::update`].
#[derive(Clone, Debug, Default)]
pub struct HostStepScratch {
    pub expired_cohorts: Vec<ComponentId>,
    pub eir_i: Vec<f64>,
    pub eir_l: Vec<f64>,
}

/// Simulated human individual (`OM::Host::Human`).
#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
pub struct Human {
    pub dob: SimTime,
    pub dead: bool,
    pub monitoring_age_group: usize,
    pub next_cts_dist: u32,
    pub cohort_set: u32,
    pub sub_pop_exp: BTreeMap<ComponentId, SimTime>,
    pub rng: LocalRng,
    pub per_host: PerHostState,
    pub inf_incidence: InfectionIncidenceState,
    pub within_host: WithinHostState,
    pub clinical: ClinicalState,
    pub vaccine: PerHumanVaccine,
}

impl Human {
    /// Constructs a new `Human` born at `dob`, consuming 1 `LocalRng` stream from `master_rng`
    /// and initializing sub-models in exact C++ `Human::Human(SimTime)` order (`Human.cpp:109-122`).
    #[allow(clippy::too_many_arguments)]
    pub fn new(
        dob: SimTime,
        master_rng: &mut MasterRng,
        options: &ModelOptions,
        wh_cfg: &WithinHostConfig,
        n_genotypes: usize,
        incidence_cfg: &IncidenceConfig,
        per_host_cfg: &PerHostConfig,
        clinical_cfg: &ClinicalConfig,
    ) -> Result<Self, SimError> {
        let mut rng = LocalRng::from_master(master_rng);
        let het = het_sample(&mut rng, options);
        let within_host =
            WithinHostState::new(&mut rng, wh_cfg, n_genotypes, het.comorbidity_factor)?;
        let inf_incidence = InfectionIncidenceState::new();
        let ii_factor = incidence_cfg.sample_availability_factor(&mut rng, 1.0)?;
        let per_host = PerHostState::new(&mut rng, per_host_cfg, het.availability_factor * ii_factor);
        let clinical = ClinicalState::new(clinical_cfg, het.treatment_seeking_factor)?;
        Ok(Self {
            dob,
            dead: false,
            monitoring_age_group: 0,
            next_cts_dist: 0,
            cohort_set: 0,
            sub_pop_exp: BTreeMap::new(),
            rng,
            per_host,
            inf_incidence,
            within_host,
            clinical,
            vaccine: PerHumanVaccine::default(),
        })
    }

    /// Host age in days at `time` (`Human::age`).
    #[inline]
    #[must_use]
    pub const fn age(&self, time: SimTime) -> SimTime {
        time - self.dob
    }

    /// Current monitoring `(age_group, cohort_set)` context.
    #[inline]
    #[must_use]
    pub const fn host_mon_ctx(&self) -> HostMonCtx {
        HostMonCtx {
            age_group: self.monitoring_age_group,
            cohort_set: self.cohort_set,
        }
    }

    /// Projects this `Human` into a split-borrow [`IntervHost`] view for `om-interventions`.
    #[inline]
    pub fn as_interv_host(&mut self) -> IntervHost<'_> {
        IntervHost {
            core: IntervHostCore {
                dob: self.dob,
                next_cts_dist: &mut self.next_cts_dist,
                age_group: self.monitoring_age_group,
                cohort_set: &mut self.cohort_set,
                sub_pop_exp: &mut self.sub_pop_exp,
                vaccine: &mut self.vaccine,
                per_host: &mut self.per_host,
                clinical: &mut self.clinical,
            },
            rng: &mut self.rng,
            within_host: &mut self.within_host,
        }
    }

    /// Survey summarization for one human (`Host::summarize` in `Human.cpp:207-223`).
    #[allow(clippy::too_many_arguments)]
    pub fn summarize(
        &mut self,
        survey_only_new_ep: bool,
        clock: &SimClock,
        wh_cfg: &WithinHostConfig,
        clinical_cfg: &ClinicalConfig,
        drugs: &DrugRegistry,
        mon_diag: &Diagnostic,
        remove_at: &RemoveAtIds,
        mon: &mut MonitoringState,
    ) {
        if survey_only_new_ep && self.clinical.is_existing_case(clinical_cfg, clock.now()) {
            return;
        }
        let ctx = self.host_mon_ctx();
        mon.record_host_stat(Measure::NHost, ctx, 1.0, 0, 0, 0);
        mon.record_host_stat(Measure::SumAge, ctx, in_years(self.age(clock.now())), 0, 0, 0);
        let patent = self.within_host.summarize(
            &mut self.rng,
            wh_cfg,
            clock,
            drugs,
            mon_diag,
            mon,
            &ctx,
        );
        self.inf_incidence.summarize(mon, &ctx);

        if patent && mon.is_reported() {
            let mut iv = self.as_interv_host();
            iv.core.remove_first_event(
                clock,
                remove_at,
                SubPopRemoveKind::OnFirstInfection,
                mon,
            );
        }
    }

    /// Advances one human through a single simulation step (`Host::update` in `Human.cpp:225-275`).
    #[allow(clippy::too_many_arguments)]
    pub fn update(
        &mut self,
        clock: &SimClock,
        transmission: &mut TransmissionModel,
        per_host_cfg: &PerHostConfig,
        incidence_cfg: &IncidenceConfig,
        wh_cfg: &WithinHostConfig,
        clinical_cfg: &ClinicalConfig,
        neonatal: &NeonatalMortality,
        infant_mortality: &mut InfantMortality,
        genotypes: &GenotypeRegistry,
        diags: &DiagnosticRegistry,
        drugs: &DrugRegistry,
        vaccine_reg: &VaccineRegistry,
        interv_ctx: &IntervExecCtx<'_>,
        mon: &mut MonitoringState,
        scratch: &mut HostStepScratch,
    ) -> Result<i32, SimError> {
        let age0 = self.age(clock.ts0());
        if self.clinical.is_dead(age0, clock.max_human_age()) {
            self.dead = true;
            return Ok(0);
        }

        mon.age_groups
            .update_age_group(&mut self.monitoring_age_group, age0);
        self.as_interv_host().core.update_cohort_set(clock, mon);

        let age1 = in_years(self.age(clock.ts1()));
        let ctx = self.host_mon_ctx();
        scratch.expired_cohorts.clear();

        let all_eir = transmission.get_eir(
            clock,
            &mut self.rng,
            &mut self.per_host,
            per_host_cfg,
            age0,
            age1,
            genotypes.n(),
            mon,
            ctx,
            &mut scratch.expired_cohorts,
            &mut scratch.eir_i,
            &mut scratch.eir_l,
        )?;
        for &exp_id in &scratch.expired_cohorts {
            self.sub_pop_exp.remove(&exp_id);
        }

        let sum_eir_i: f64 = scratch.eir_i.iter().sum();
        let x = if all_eir > 0.0 { sum_eir_i / all_eir } else { 0.0 };

        let expected = self.inf_incidence.expected_num_new_infections(
            &mut self.rng,
            incidence_cfg,
            all_eir,
            self.per_host.relative_availability_het,
            clock.one_ts(),
            clock.ts1(),
            &self.vaccine,
            vaccine_reg,
        )?;
        // C++ RNG order: sample indigenous (`_l`) FIRST, then introduced (`_i`) SECOND (`Human.cpp:265-266`).
        let mut n_new_l = InfectionIncidenceState::sample_num_new_infections(
            &mut self.rng,
            (1.0 - x) * expected,
        )?;
        let mut n_new_i =
            InfectionIncidenceState::sample_num_new_infections(&mut self.rng, x * expected)?;

        self.within_host.update(
            &mut self.rng,
            wh_cfg,
            clock,
            genotypes,
            drugs,
            &self.vaccine,
            vaccine_reg,
            &mut n_new_i,
            &mut n_new_l,
            &scratch.eir_i,
            &scratch.eir_l,
            age1,
        )?;
        let total_new =
            InfectionIncidenceState::report_num_new_infections(mon, &ctx, n_new_i, n_new_l);

        let age_now_or_ts1 = self.age(clock.now_or_ts1());
        let mut clin = self.clinical.clone();
        {
            let mut core = IntervHostCore {
                dob: self.dob,
                next_cts_dist: &mut self.next_cts_dist,
                age_group: self.monitoring_age_group,
                cohort_set: &mut self.cohort_set,
                sub_pop_exp: &mut self.sub_pop_exp,
                vaccine: &mut self.vaccine,
                per_host: &mut self.per_host,
                clinical: &mut self.clinical,
            };
            let mut bridge = IntervClinicalBridge {
                core: &mut core,
                ctx: interv_ctx,
                clock,
            };
            clin.update(
                clinical_cfg,
                neonatal,
                &mut bridge,
                &mut self.rng,
                &mut self.within_host,
                wh_cfg,
                clock,
                diags,
                drugs,
                mon,
                age1,
                age0,
                age_now_or_ts1,
                age0 == 0,
            )?;
        }
        self.clinical = clin;
        self.clinical
            .update_infant_deaths(infant_mortality, clock, age0);
        Ok(total_new)
    }
}
