//! Golden trajectory and 200-infection stochastic distribution parity tests ported from
//! C++ `unittest/PennyInfectionSuite.h`, `unittest/MolineauxInfectionSuite.h`, and
//! `unittest/EmpiricalInfectionSuite.h`.
#![forbid(unsafe_code)]

use om_core::{ModelName, ModelOptions, Parameters, SimTime, mod_nn};
use om_rng::LocalRng;
use om_within_host::{
    CommonInfection, CommonInfectionConfig, EmpiricalConfig, InfectionOrigin, MolineauxConfig,
    MolineauxInfection, PennyConfig, PennyInfection,
};
use std::path::{Path, PathBuf};

const LATENT_P_DAYS: SimTime = 15;
const START_T0: SimTime = 30389; // sim::fromYearsN(83.2591) at 1-day interval

fn unittest_dir() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../../unittest")
}

fn read_f64_list(file_name: &str) -> Vec<f64> {
    let text = std::fs::read_to_string(unittest_dir().join(file_name))
        .unwrap_or_else(|e| panic!("failed to read {file_name}: {e}"));
    text.split_whitespace()
        .map(|tok| tok.parse::<f64>().expect("valid float"))
        .collect()
}

fn assert_approx_tol(expected: f64, actual: f64, rel_tol: f64, abs_tol: f64, ctx: &str) {
    let diff = (expected - actual).abs();
    let bound = abs_tol.max(rel_tol * expected.abs().max(actual.abs()));
    assert!(
        diff <= bound,
        "{ctx}: expected {expected}, got {actual} (diff={diff:.3e} > bound={bound:.3e})"
    );
}

fn molineaux_config(mode: &str, repl_gamma: bool) -> MolineauxConfig {
    let mut entries: Vec<(&str, bool)> = vec![("MOLINEAUX_WITHIN_HOST_MODEL", true)];
    match mode {
        "original" => {}
        "pairwise" => entries.push(("MOLINEAUX_PAIRWISE_SAMPLE", true)),
        other => panic!("unsupported mode {other}"),
    }
    if repl_gamma {
        entries.push(("PARASITE_REPLICATION_GAMMA", true));
    }
    let opts = ModelOptions::from_xml_entries(ModelName::None, entries, 1).expect("molineaux opts");
    let params = Parameters::from_xml_entries(
        ModelName::None,
        [
            (15, 0.177_378_570_987_455),
            (34, 4.7601),
            (35, 0.5008),
            (36, 2.2736),
            (37, 0.2315),
        ],
    )
    .expect("molineaux params");
    MolineauxConfig::new(&params, &opts).expect("molineaux cfg")
}

fn linear_regression_slope(xs: &[f64], ys: &[f64]) -> f64 {
    assert_eq!(xs.len(), ys.len());
    let n = xs.len() as f64;
    let mx = xs.iter().sum::<f64>() / n;
    let my = ys.iter().sum::<f64>() / n;
    let mut num = 0.0;
    let mut den = 0.0;
    for (&x, &y) in xs.iter().zip(ys.iter()) {
        let dx = x - mx;
        num += dx * (y - my);
        den += dx * dx;
    }
    num / den
}

fn sample_sd(vals: &[f64]) -> f64 {
    if vals.len() < 2 {
        return f64::NAN;
    }
    let mean = vals.iter().sum::<f64>() / (vals.len() as f64);
    let var = vals.iter().map(|&v| (v - mean).powi(2)).sum::<f64>() / ((vals.len() - 1) as f64);
    var.sqrt()
}

#[test]
fn penny_thresholds_and_111_day_circulating_sequestered_golden() {
    let opts = ModelOptions::from_xml_entries(ModelName::None, [], 1).unwrap();
    let pcfg = PennyConfig::new(&opts);
    let mut rng = LocalRng::new(1095, 721_347_520_444_481_703);

    let inf = PennyInfection::new(&mut rng, &pcfg, START_T0, u32::MAX, InfectionOrigin::Indigenous);
    assert_approx_tol(30939.0831, inf.threshold_n, 1e-6, 1e-4, "Penny threshold_N");
    assert_approx_tol(350.53964, inf.threshold_c, 1e-6, 1e-5, "Penny threshold_C");
    assert_approx_tol(315.21947, inf.threshold_v, 1e-6, 1e-5, "Penny threshold_V");

    let expected_cir = read_f64_list("PennyCirDens.txt");
    let expected_seq = read_f64_list("PennySeqDens.txt");
    assert_eq!(expected_cir.len(), expected_seq.len());

    let cfg = CommonInfectionConfig::Penny(pcfg);
    let mut wrapped = CommonInfection::Penny(inf);
    let mut now = START_T0;
    let mut step = 0usize;
    loop {
        let extinct = wrapped.update(&cfg, &mut rng, 1.0, now, LATENT_P_DAYS, f64::NAN);
        let mut age_days = now - START_T0 - LATENT_P_DAYS;
        while age_days < 0 {
            age_days += 6;
        }
        let CommonInfection::Penny(ref p) = wrapped else {
            unreachable!()
        };
        let cir = p.base.density;
        let seq = p.seq_densities[mod_nn(age_days, 6) as usize];
        assert!(step < expected_cir.len(), "Penny ran past golden trajectory length");
        assert_approx_tol(expected_cir[step], cir, 1e-5, 1e-8, &format!("Penny cir[{step}]"));
        assert_approx_tol(expected_seq[step], seq, 1e-5, 1e-8, &format!("Penny seq[{step}]"));
        now += 1;
        step += 1;
        if extinct {
            break;
        }
    }
    assert_eq!(step, expected_cir.len());
}

#[test]
fn molineaux_81_day_single_trajectory_golden() {
    let mcfg = molineaux_config("pairwise", false);
    let expected = read_f64_list("MolineauxCirDens.txt");
    let mut rng = LocalRng::new(1095, 721_347_520_444_481_703);

    let inf = MolineauxInfection::new(&mut rng, &mcfg, START_T0, u32::MAX, InfectionOrigin::Indigenous);
    let cfg = CommonInfectionConfig::Molineaux(mcfg);
    let mut wrapped = CommonInfection::Molineaux(Box::new(inf));

    let mut now = START_T0;
    let mut day = 0usize;
    loop {
        let extinct = wrapped.update(&cfg, &mut rng, 1.0, now, LATENT_P_DAYS, 71.43);
        let age = now - START_T0 - LATENT_P_DAYS;
        if age >= 0 {
            assert!(day < expected.len(), "Molineaux ran past golden trajectory");
            assert_approx_tol(
                expected[day],
                wrapped.base().density,
                1e-5,
                1e-8,
                &format!("Molineaux dens[{day}]"),
            );
            day += 1;
        }
        now += 1;
        if extinct {
            break;
        }
    }
    assert_eq!(day, expected.len());
}

#[test]
fn molineaux_200_infection_stochastic_quantile_tables_match_cpp() {
    for (mode, repl_gamma, table_file) in [
        ("original", false, "MolineauxStatsOrig"),
        ("original", true, "MolineauxStatsOrigRG"),
        ("pairwise", false, "MolineauxStatsPairwise"),
        ("pairwise", true, "MolineauxStatsPairwiseRG"),
    ] {
        let mcfg = molineaux_config(mode, repl_gamma);
        let cfg = CommonInfectionConfig::Molineaux(mcfg.clone());
        let mut rng = LocalRng::new(1095, 721_347_520_444_481_703);
        let n_runs = 200usize;

        let mut init_slope = vec![f64::NAN; n_runs];
        let mut log_1st_max = vec![f64::NAN; n_runs];
        let mut no_max = vec![0.0; n_runs];
        let mut slope_max = vec![f64::NAN; n_runs];
        let mut gm_interv = vec![f64::NAN; n_runs];
        let mut sd_log = vec![f64::NAN; n_runs];
        let mut prop_pos_1st = vec![f64::NAN; n_runs];
        let mut prop_pos_2nd = vec![f64::NAN; n_runs];
        let mut last_pos_day = vec![f64::NAN; n_runs];

        for run in 0..n_runs {
            let inf = MolineauxInfection::new(&mut rng, &mcfg, START_T0, u32::MAX, InfectionOrigin::Indigenous);
            let mut wrapped = CommonInfection::Molineaux(Box::new(inf));
            let mut dens = Vec::new();
            let mut now = START_T0;
            while !wrapped.update(&cfg, &mut rng, 1.0, now, LATENT_P_DAYS, 71.43) {
                dens.push(wrapped.base().density);
                now += 1;
            }

            let step = 2usize;
            let mut first_pos = 0usize;
            let mut last_pos = 0usize;
            let mut maxima_t = Vec::new();
            let mut maxima_ld = Vec::new();
            let mut day = 0usize;
            while day < dens.len() {
                if first_pos == 0 && dens[day] > 0.0 {
                    first_pos = day;
                }
                if dens[day] > 0.0 {
                    last_pos = day;
                }
                if day >= step
                    && day + step < dens.len()
                    && dens[day] > dens[day - step]
                    && dens[day] > dens[day + step]
                {
                    maxima_t.push(day as f64);
                    maxima_ld.push(dens[day].log10());
                }
                day += step;
            }

            last_pos_day[run] = (last_pos - first_pos) as f64;
            no_max[run] = maxima_t.len() as f64;
            if maxima_t.is_empty() {
                continue;
            }
            log_1st_max[run] = maxima_ld[0];

            let len_init = ((maxima_t[0] as usize - first_pos) / step) + 1;
            let mut xs = Vec::with_capacity(len_init);
            let mut ys = Vec::with_capacity(len_init);
            for i in 0..len_init {
                let d = step * i + first_pos;
                xs.push(d as f64);
                ys.push(dens[d].log10());
            }
            init_slope[run] = linear_regression_slope(&xs, &ys);
            slope_max[run] = linear_regression_slope(&maxima_t, &maxima_ld);

            let mut gm = 1.0f64;
            // Matches MolineauxInfectionSuite.h:264 (`vector<double> log_intervals(maxima_t.size() - 1, 0)`)
            let mut log_intervals = vec![0.0; maxima_t.len() - 1];
            for i in 1..maxima_t.len() {
                let interval = maxima_t[i] - maxima_t[i - 1];
                gm *= interval;
                log_intervals.push(interval.log10());
            }
            gm_interv[run] = gm.powf(1.0 / ((maxima_t.len() - 1) as f64));
            sd_log[run] = sample_sd(&log_intervals);

            let mut mid_pos = (first_pos + last_pos) / 2;
            mid_pos = (mid_pos / step) * step;
            let detect_lim = 10.0;
            let mut pos_obs = 0.0;
            let mut d = first_pos;
            while d <= mid_pos {
                if dens[d] > detect_lim {
                    pos_obs += 1.0;
                }
                d += step;
            }
            prop_pos_1st[run] = pos_obs / (((mid_pos - first_pos) / step + 1) as f64);

            pos_obs = 0.0;
            d = mid_pos + step;
            while d <= last_pos {
                if dens[d] > detect_lim {
                    pos_obs += 1.0;
                }
                d += step;
            }
            prop_pos_2nd[run] = pos_obs / (((last_pos - mid_pos) / step) as f64);
        }

        let mut series: [(&str, &mut [f64]); 9] = [
            ("init_slope", &mut init_slope),
            ("log_1st_max", &mut log_1st_max),
            ("no_max", &mut no_max),
            ("slope_max", &mut slope_max),
            ("GM_interv", &mut gm_interv),
            ("SD_log", &mut sd_log),
            ("prop_pos_1st", &mut prop_pos_1st),
            ("prop_pos_2nd", &mut prop_pos_2nd),
            ("last_pos_day", &mut last_pos_day),
        ];
        for (_, arr) in &mut series {
            arr.sort_by(|a, b| a.total_cmp(b));
        }

        let last = n_runs - 1;
        let idxs = [
            (last + 10) / 20,      // c5
            (last + 2) / 4,        // q1
            last.div_ceil(2),      // med
            (last * 3 + 2) / 4,    // q3
            (last * 19 + 10) / 20, // c95
        ];

        let table_text = std::fs::read_to_string(unittest_dir().join(table_file)).unwrap();
        let mut lines = table_text.lines();
        assert_eq!(lines.next().unwrap().trim(), "stat\tc5\tq1\tmed\tq3\tc95");
        for (name, arr) in &series {
            let row: Vec<&str> = lines.next().unwrap().split_whitespace().collect();
            assert_eq!(row[0], *name);
            for (q_i, &idx) in idxs.iter().enumerate() {
                let exp_q: f64 = row[q_i + 1].parse().unwrap();
                assert_approx_tol(
                    exp_q,
                    arr[idx],
                    1e-4,
                    1e-4,
                    &format!("{table_file}::{name}[q{q_i}]"),
                );
            }
        }
    }
}

#[test]
fn empirical_autoregressive_golden_trajectories() {
    let ecfg = EmpiricalConfig::new(None).expect("load embedded autoRegressionParameters.csv");
    let cfg = CommonInfectionConfig::Empirical(Box::new(ecfg));

    let run_case = |factors: &[f64]| -> f64 {
        let mut rng = LocalRng::new(3_978_236_241, 721_347_520_444_481_703);
        let mut inf = CommonInfection::create(
            &cfg,
            &mut rng,
            START_T0,
            u32::MAX,
            InfectionOrigin::Indigenous,
        );
        // EmpiricalInfectionSuite::setUp increments sim::ts1() 15 times, then each testUpdated*Inf
        // calls UnittestUtil::incrTime(1) BEFORE infection->update(..., sim::ts1()), so the first
        // post-setup update occurs at `now = START_T0 + 16` (`bs_age = 1`).
        for d in 0..15 {
            inf.update(&cfg, &mut rng, 1.0, START_T0 + d, LATENT_P_DAYS, f64::NAN);
        }
        for (now, &f) in (START_T0 + 16..).zip(factors.iter()) {
            inf.update(&cfg, &mut rng, f, now, LATENT_P_DAYS, f64::NAN);
        }
        inf.base().density
    };

    assert_approx_tol(0.0, run_case(&[]), 1e-7, 1e-12, "Empirical newInf");
    assert_approx_tol(2.3427793, run_case(&[1.0]), 1e-6, 1e-7, "Empirical step 1");
    assert_approx_tol(0.42220637, run_case(&[1.0, 1.0]), 1e-6, 1e-7, "Empirical step 2");
    assert_approx_tol(1.2290052, run_case(&[1.0, 1.0, 1.0]), 1e-6, 1e-7, "Empirical step 3");
    assert_approx_tol(0.4272347, run_case(&[1.0, 1.0, 1.0, 1.0]), 1e-6, 1e-7, "Empirical step 4");
    assert_approx_tol(0.042220637, run_case(&[1.0, 0.1]), 1e-6, 1e-8, "Empirical reduced step 2");
    assert_approx_tol(0.16787395, run_case(&[0.1, 1.0]), 1e-6, 1e-8, "Empirical reduced step 1->2");
}
