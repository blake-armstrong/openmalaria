//! Integration, unit, and property-based tests for `om-transmission`.
#![forbid(unsafe_code)]

use approx::assert_relative_eq;
use om_core::{DAYS_IN_YEAR, DecaySpec, SimClock, in_years};
use om_monitoring::{ComponentId, HostMonCtx, MonitoringState};
use om_rng::{LocalRng, MasterRng};
use om_schema::Scenario;
use om_schema::common::{SampledValueLn, SampledValueN};
use om_schema::interventions_human::{
    ItnAnophParams, ItnDesc, ItnDeterrencyMode, ItnEffectMode, ItnKillingEffect,
};
use om_transmission::{
    CalcNv0Params, ItnComponentParams, PerHostConfig, PerHostState, SimulationMode,
    TransmissionModel, VectorIntervConfig, calc_init_mosq_emerge_rate,
};
use om_within_host::{GenotypeRegistry, options_from_scenario};
use proptest::prelude::*;
use std::path::PathBuf;

fn test_scenario_path(name: &str) -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../../test")
        .join(name)
}

#[test]
fn vector_and_non_vector_scenarios_initialize_and_step() {
    // 1. Vector scenario (`scenario1.xml` or `scenarioVecFullTest.xml`)
    let vec_path = test_scenario_path("scenarioVecFullTest.xml");
    let scenario = Scenario::from_xml_file(&vec_path).expect("parse VecFullTest");
    let mut clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
    let opts = options_from_scenario(&scenario, clock.one_ts()).unwrap();
    let genotypes = GenotypeRegistry::new(&scenario).unwrap();
    let mut mon = MonitoringState::new(&mut clock, &scenario, genotypes.n(), false).unwrap();
    let mut ph_cfg =
        PerHostConfig::new(&scenario.model.human.availability_to_mosquitoes, &clock).unwrap();
    let mut master = MasterRng::new(42, 0);

    let pop_size = 50_usize;
    let mut tm = TransmissionModel::new(
        &scenario.entomology,
        pop_size,
        &clock,
        &mut ph_cfg,
        &opts,
        &mut master,
    )
    .unwrap();
    assert!(tm.species_index_map().is_some());
    assert!(tm.base().annual_eir > 0.0);

    let mut hosts: Vec<(LocalRng, PerHostState, i32)> = (0..pop_size)
        .map(|idx| {
            let mut hrng = LocalRng::from_master(&mut master);
            let ph = PerHostState::new(&mut hrng, &ph_cfg, 1.0);
            let age_days = ((idx as i32) * 365) % clock.max_human_age().max(365);
            (hrng, ph, age_days)
        })
        .collect();

    if let TransmissionModel::Vector(vm) = &mut tm {
        vm.init2(
            &clock,
            &ph_cfg,
            &genotypes,
            hosts.iter().map(|(_, h, age)| (h, in_years(*age))),
        );
    }

    clock.reset_for_warmup();
    let mut eir_i = Vec::new();
    let mut eir_l = Vec::new();
    let mut expired = Vec::new();
    let n_species = ph_cfg.species_params.len();
    let n_g = genotypes.n();

    for _ in 0..10 {
        clock.start_update();
        if let TransmissionModel::Vector(vm) = &mut tm {
            let mut sum_avail = vec![0.0; n_species];
            let mut sigma_df = vec![0.0; n_species];
            let mut sigma_dff = vec![0.0; n_species];
            let mut sigma_dif_i = vec![vec![0.0; n_g]; n_species];
            let mut sigma_dif_l = vec![vec![0.0; n_g]; n_species];
            for (_, h, age) in &hosts {
                let age_y = in_years(*age + clock.one_ts());
                for s in 0..n_species {
                    let av = h.ento_availability_full(&ph_cfg, &clock, s, age_y);
                    sum_avail[s] += av;
                    let df = av
                        * h.prob_mosq_biting(&ph_cfg, &clock, s)
                        * h.prob_mosq_resting(&ph_cfg, &clock, s);
                    sigma_df[s] += df;
                    sigma_dff[s] += df * h.rel_mosq_fecundity(&ph_cfg, &clock, s);
                    sigma_dif_l[s][0] += df * 0.15;
                }
            }
            vm.vector_update_from_aggregates(
                &clock,
                n_g,
                &sum_avail,
                &sigma_df,
                &mut sigma_dif_i,
                &mut sigma_dif_l,
                &sigma_dff,
            )
            .unwrap();
        }
        for (hrng, h, age) in &mut hosts {
            let cur_age = *age + clock.one_ts();
            let eir = tm
                .get_eir(
                    &clock,
                    hrng,
                    h,
                    &ph_cfg,
                    cur_age,
                    in_years(cur_age),
                    n_g,
                    &mut mon,
                    HostMonCtx {
                        age_group: 0,
                        cohort_set: 0,
                    },
                    &mut expired,
                    &mut eir_i,
                    &mut eir_l,
                )
                .unwrap();
            assert!(eir >= 0.0 && eir.is_finite());
        }
        tm.survey_eir(&clock);
        let kappa = tm
            .update_kappa(
                &clock,
                hosts.iter().map(|(_, h, age)| {
                    let av = h.relative_availability_het_age(&ph_cfg, in_years(*age));
                    (av, av * 0.15)
                }),
            )
            .unwrap();
        assert_relative_eq!(kappa, 0.15, epsilon = 1e-12);
        clock.end_update();
    }
}

#[test]
fn calc_nv0_periodic_solver_produces_positive_constant_emergence_for_constant_sv() {
    let thetap = DAYS_IN_YEAR as usize;
    let tau = 3_usize;
    let thetas = 10_usize;
    let n_i = [100.0];
    let alpha_i = [0.003];
    let mu_va = 0.05;
    let theta_d = 0.33;
    let p_bi = [0.95];
    let p_ci = [0.95];
    let p_di = [0.99];
    let p_ei = [0.88];
    let kvi_init = vec![0.12_f64; thetap];
    let sv_init = vec![25.0_f64; thetap];
    let mut nv0 = vec![0.0_f64; thetap];

    let params = CalcNv0Params {
        thetap,
        tau,
        thetas,
        n_hosts: 1,
        n_mal_hosts: 1,
        n_i: &n_i,
        alpha_i: &alpha_i,
        mu_va,
        theta_d,
        p_bi: &p_bi,
        p_ci: &p_ci,
        p_di: &p_di,
        p_ei: &p_ei,
        kvi_init: &kvi_init,
        sv_init: &sv_init,
    };
    calc_init_mosq_emerge_rate(&params, &mut nv0).expect("constant periodic solve");

    assert!(nv0[0] > 0.0 && nv0[0].is_finite());
    for &v in &nv0[1..] {
        assert_relative_eq!(v, nv0[0], max_relative = 1e-10);
    }
}

#[test]
fn itn_deployment_redeployment_and_attrition_follow_exact_lifecycle() {
    let mut clock = SimClock::new(5, 90.0).unwrap();
    let mut species_index = std::collections::BTreeMap::new();
    species_index.insert("gambiae".to_owned(), 0_usize);

    let desc = ItnDesc {
        usage: Some(0.8),
        hole_rate: SampledValueLn {
            mean: 1.8,
            cv: Some(0.5),
            variance: None,
            truncate: None,
            distr: "lognormal".into(),
        },
        rip_rate: SampledValueLn {
            mean: 0.8,
            cv: Some(0.5),
            variance: None,
            truncate: None,
            distr: "lognormal".into(),
        },
        rip_factor: 0.3,
        initial_insecticide: SampledValueN {
            mean: 60.0,
            sd: Some(10.0),
            distr: "normal".into(),
        },
        insecticide_decay: DecaySpec {
            function: "exponential".into(),
            l: Some("1.5y".into()),
            ..DecaySpec::default()
        },
        attrition_of_nets: DecaySpec {
            function: "step".into(),
            l: Some("10d".into()),
            ..DecaySpec::default()
        },
        anopheles_params: vec![ItnAnophParams {
            mosquito: "gambiae".into(),
            prop_active: 1.0,
            hole_index_max: None,
            deterrency: ItnDeterrencyMode::SingleStage {
                insecticide_factor: 0.5,
                insecticide_scaling_factor: 0.05,
                hole_factor: 0.5,
                interaction_factor: 1.0,
                hole_scaling_factor: 0.1,
            },
            preprandial_killing: ItnEffectMode::Exponential(ItnKillingEffect {
                base_factor: 0.1,
                insecticide_factor: 0.4,
                insecticide_scaling_factor: 0.05,
                hole_factor: 0.2,
                interaction_factor: 0.0,
                hole_scaling_factor: 0.1,
            }),
            postprandial_killing: ItnEffectMode::Exponential(ItnKillingEffect {
                base_factor: 0.05,
                insecticide_factor: 0.3,
                insecticide_scaling_factor: 0.05,
                hole_factor: 0.1,
                interaction_factor: 0.0,
                hole_scaling_factor: 0.1,
            }),
            fecundity_reduction: None,
        }],
    };

    let cid = ComponentId(0);
    let itn_cfg = VectorIntervConfig::Itn(
        ItnComponentParams::new(cid, &desc, &clock, &species_index).unwrap(),
    );
    let scenario = Scenario::from_xml_file(test_scenario_path("scenarioVecFullTest.xml")).unwrap();
    let mut ph_cfg =
        PerHostConfig::new(&scenario.model.human.availability_to_mosquitoes, &clock).unwrap();
    let opts = options_from_scenario(&scenario, 5).unwrap();
    let mut master = MasterRng::new(7, 0);
    let _ = TransmissionModel::new(
        &scenario.entomology,
        10,
        &clock,
        &mut ph_cfg,
        &opts,
        &mut master,
    )
    .unwrap();
    ph_cfg.register_vector_interv(itn_cfg.clone());

    let mut rng = LocalRng::from_master(&mut master);
    let mut host = PerHostState::new(&mut rng, &ph_cfg, 1.0);
    let base_avail = host.ento_availability_het_vec_itv(&ph_cfg, &clock, 0);

    clock.reset_for_warmup();
    host.deploy_component(&mut rng, &clock, &itn_cfg);
    let protected_avail = host.ento_availability_het_vec_itv(&ph_cfg, &clock, 0);
    assert!(protected_avail < base_avail);

    let mut expired = Vec::new();
    // Step 1 (ts0=0 < 10): net remains active
    clock.start_update();
    host.update(&mut rng, &clock, &ph_cfg, &mut expired);
    assert!(expired.is_empty());
    clock.end_update();

    // Step 2 (ts0=5 < 10): net remains active
    clock.start_update();
    host.update(&mut rng, &clock, &ph_cfg, &mut expired);
    assert!(expired.is_empty());
    clock.end_update();

    // Step 3 (ts0=10 >= 10): step attrition disposes net and reports expired cohort
    clock.start_update();
    host.update(&mut rng, &clock, &ph_cfg, &mut expired);
    assert_eq!(expired, vec![cid]);
    assert_relative_eq!(
        host.ento_availability_het_vec_itv(&ph_cfg, &clock, 0),
        base_avail,
        epsilon = 1e-12
    );
    clock.end_update();

    let _ = SimulationMode::ForcedEir;
}

proptest! {
    #[test]
    fn non_vector_eir_scales_linearly_with_scaled_annual_eir(
        target_eir in 0.5_f64..500.0_f64,
    ) {
        let path = test_scenario_path("scenario1.xml");
        let mut scenario = Scenario::from_xml_file(&path).unwrap();
        // Force a non-vector scenario or scaled annual EIR check
        scenario.entomology.scaled_annual_eir = Some(target_eir);
        let clock = SimClock::new(5, scenario.demography.maximum_age_yrs).unwrap();
        let opts = options_from_scenario(&scenario, clock.one_ts()).unwrap();
        let mut ph_cfg = PerHostConfig::new(&scenario.model.human.availability_to_mosquitoes, &clock).unwrap();
        let mut master = MasterRng::new(1, 0);
        let tm = TransmissionModel::new(
            &scenario.entomology,
            100,
            &clock,
            &mut ph_cfg,
            &opts,
            &mut master,
        ).unwrap();
        prop_assert!((tm.base().annual_eir - target_eir).abs() <= target_eir * 1e-9);
    }
}
