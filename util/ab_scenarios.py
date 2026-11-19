import argparse
import concurrent.futures
import gzip
import hashlib
import inspect
import os
import pickle
import re
import shutil
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEST = os.path.join(REPO, "test")
SCHEMA = os.path.join(REPO, "schema")


def read(name):
    with open(os.path.join(TEST, name)) as f:
        return f.read()


def rep(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"expected exactly one {old!r}")
    return text.replace(old, new)


def drop_element(text, start, end):
    i = text.index(start)
    j = text.index(end, i) + len(end)
    return text[:i] + text[j:]


DELAYED_TREAT_PKPD = re.compile(r'<treatPKPD schedule="(\w+)" dosage="(\w+)" delay_h="(\d+)"/>')
HOUR = re.compile(r'hour="(\d+)"')


def delays_as_schedules(text):
    for schedule, dosage, delay in dict.fromkeys(DELAYED_TREAT_PKPD.findall(text)):
        name = f"{schedule}_after_{delay}h"
        text = text.replace(f'<treatPKPD schedule="{schedule}" dosage="{dosage}" delay_h="{delay}"/>',
                            f'<treatPKPD schedule="{name}" dosage="{dosage}"/>')
        if f'<schedule name="{name}">' in text:
            continue
        m = re.search(rf'( *)<schedule name="{schedule}">\n(.*?)\n *</schedule>\n', text, re.S)
        if m.group(2).count("hour=") != len(HOUR.findall(m.group(2))):
            raise ValueError(f"schedule {schedule} has a non-integer hour")
        body = HOUR.sub(lambda h: f'hour="{int(h.group(1)) + int(delay)}"', m.group(2))
        text = text[:m.end()] + f'{m.group(1)}<schedule name="{name}">\n{body}\n{m.group(1)}</schedule>\n' + text[m.end():]
    if "delay_h=" in text:
        raise ValueError("a treatPKPD delay_h in another form")
    return text


def drop_parameter(text, number):
    return re.sub(rf'\s*<parameter [^>]*number="{number}"[^>]*/>', "", text, count=1)


class Variant:
    def __init__(self, name, scenario, transform=lambda s: s, args=(), omit_resource=None, runs=1,
                 pass_scenario=True, before_run=None):
        self.name = name
        self.scenario = scenario
        self.transform = transform
        self.args = list(args)
        self.omit_resource = omit_resource
        self.runs = runs
        self.pass_scenario = pass_scenario
        self.before_run = before_run


def truncate_checkpoint_before_resume(work, index):
    if index == 1:
        path = os.path.join(work, "checkpoint0.gz")
        with open(path, "rb") as f:
            data = f.read()
        with open(path, "wb") as f:
            f.write(data[:len(data) // 2])


def extend_checkpoint_before_resume(work, index):
    if index == 1:
        path = os.path.join(work, "checkpoint0.gz")
        with gzip.open(path, "rb") as f:
            data = f.read()
        with open(path, "wb") as f:
            f.write(gzip.compress(data + bytes(9), mtime=0))


def drugs_in_warmup_without_by_drug_measures(s):
    s = rep(s, '<treatSimple durationLiver="0" durationBlood="1t"/>', '<treatPKPD schedule="CQ_3_dose" dosage="CQ"/>')
    return re.sub(r'<option name="(nHostDrugConcNonZero|sumLogDrugConcNonZero)"[^>]*/>', "", s)


def resume_with_genotypes_drugs_only(work, index):
    if index == 1:
        with open(os.path.join(work, "scenario.xml"), "w") as f:
            f.write(drugs_in_warmup_without_by_drug_measures(read(G)))


def vivax_lsd(p_no="0.3", ignore=None, puse=None, eff="0.8"):
    x = f'<liverStageDrug><pHumanCannotReceive value="{p_no}"/>'
    if ignore is not None:
        x += f'<ignoreCannotReceive value="{ignore}"/>'
    if puse is not None:
        x += f'<pUseUncomplicated value="{puse}"/>'
    return x + f'<effectivenessOnUse value="{eff}"/></liverStageDrug>'


def with_lsd(drug, liver="0"):
    def transform(s):
        s = rep(s, "<treeUCOfficial>", drug + "\n  <treeUCOfficial>")
        s = rep(s, '<treatSimple durationLiver="0"', f'<treatSimple durationLiver="{liver}"')
        return rep(s, '<option name="nLiverStageTreatments" value="false"/>',
                   '<option name="nLiverStageTreatments" value="true"/>')
    return transform


def with_change_hs(drug, first=lambda s: s):
    def transform(s):
        body = s[s.index("<healthSystem>") + len("<healthSystem>"):s.index("</healthSystem>")]
        body = rep(body, "<treeUCOfficial>", drug + "\n  <treeUCOfficial>")
        change = f'<changeHS><timedDeployment time="1360-1-1">{body}</timedDeployment></changeHS>'
        return rep(first(s), '<interventions name="no interventions">',
                   '<interventions name="no interventions">' + change)
    return transform


def second_release(p):
    def transform(s):
        s = rep(s, "<hypnozoiteRelease>", f'<hypnozoiteRelease pSecondRelease="{p}">')
        return rep(s, 'latentRelapse="15"/>',
                   'latentRelapse="15"/><secondReleaseDays mean="300" CV="0.5" distr="lognormal" latentRelapse="20"/>')
    return transform


def clin_option(option):
    return lambda s: rep(s, "<vivaxClinOption>A2j</vivaxClinOption>", f"<vivaxClinOption>{option}</vivaxClinOption>")


def rep_first(text, old, new):
    if old not in text:
        raise ValueError(f"expected {old!r}")
    return text.replace(old, new, 1)


def model_option(name):
    return lambda s: rep(s, "<ModelOptions>", f'<ModelOptions>\n      <option name="{name}" value="true"/>')


TRACKING = """<parasiteGenetics samplingMode="tracking">
    <locus name="mdr">
      <allele name="sensitive" initialFrequency="0.5" fitness="1"/>
      <allele name="resistant" initialFrequency="0.5" fitness="1"/>
    </locus>
  </parasiteGenetics>"""
SECOND_LOCUS = """</locus>
    <locus name="hrp2">
      <allele name="present" initialFrequency="0.7" fitness="1"/>
      <allele name="deleted" initialFrequency="0.2" fitness="0.9" hrp2_deletion="true"/>
      <allele name="partial" initialFrequency="0.1" fitness="0.95"/>
    </locus>"""


PHENOTYPE = "<max_killing_rate>{v}</max_killing_rate><IC50 mean=\"{ic50}\"/><slope>{slope}</slope>"
DHA = ('<drug abbrev="DHA"><PD><phenotype>' + PHENOTYPE.format(v=27.6, ic50=0.009, slope=4) + "</phenotype></PD>"
       '<PK><negligible_concentration>1e-17</negligible_concentration><k mean="25.4"/><m_exponent>0</m_exponent>'
       '<vol_dist mean="1.49"/></PK></drug>')


def artesunate(correlation="1.0", compartment2=False):
    return ('<drug abbrev="AS"><PD><phenotype>' + PHENOTYPE.format(v=27.6, ic50=0.0016, slope=4) + "</phenotype></PD>"
            '<PK><negligible_concentration>1e-45</negligible_concentration><k mean="0"/><m_exponent>0</m_exponent>'
            '<k_a mean="252"/><conversion><metabolite>DHA</metabolite><rate mean="30.96" CV="0.2" distr="lognormal"/>'
            f"<molRatio>0.741155</molRatio><IC50_log_correlation>{correlation}</IC50_log_correlation></conversion>"
            '<vol_dist mean="7.1" CV="0.3" distr="lognormal"/>' + ("<compartment2><k12 mean=\"1\"/><k21 mean=\"1\"/></compartment2>"
                                                 if compartment2 else "") + "</PK></drug>")


def piperaquine(k_a=True, compartment2=True):
    return ('<drug abbrev="PPQ3"><PD><phenotype>' + PHENOTYPE.format(v=3.45, ic50=0.020831339, slope=6)
            + "</phenotype></PD><PK><negligible_concentration>0.005</negligible_concentration>"
            '<k mean="16.314788273615637"/><m_exponent>1</m_exponent>' + ('<k_a mean="3.4825"/>' if k_a else "")
            + '<vol_dist mean="57.5625" CV="0.2" distr="lognormal"/>'
            + ('<compartment2><k12 mean="1.854166666666667"/><k21 mean="1.1545945945945946"/></compartment2>'
               if compartment2 else "")
            + '<compartment3><k13 mean="0.9027777777777778"/><k31 mean="0.07948639559767655"/></compartment3>'
            "</PK></drug>")


def with_drugs(*drugs, schedule=('<medicate drug="AS" hour="0" mg="4"/>', '<medicate drug="PPQ3" hour="0" mg="18"/>')):
    def transform(s):
        s = rep(s, "</drugs>", "".join(drugs) + "</drugs>")
        return rep(s, '<medicate drug="CQ" hour="0" mg="10"/>', '<medicate drug="CQ" hour="0" mg="10"/>'
                   + "".join(schedule))
    return transform


def with_ic50_cv(transform):
    def apply(s):
        s = transform(s)
        for mean in ("0.009", "0.0016"):
            s = rep(s, f'<IC50 mean="{mean}"/>', f'<IC50 mean="{mean}" CV="0.5" distr="lognormal"/>')
        return s
    return apply


def duplicate_cq(s):
    i = s.index('<drug abbrev="CQ">')
    j = s.index("</drug>", i) + len("</drug>")
    return s[:j] + s[i:j] + s[j:]


SENSITIVE = '<restriction onLocus="mdr" toAllele="sensitive"/>'
RESISTANT = '<restriction onLocus="mdr" toAllele="resistant"/>'


NMF = """<NonMalariaFevers>
        <incidence>
          <group lowerbound="0" value="0.32"/>
          <group lowerbound="5" value="0.25"/>
          <group lowerbound="20" value="0.18"/>
        </incidence>
      </NonMalariaFevers>"""


def nmf_on(s):
    return rep(s, '<option name="NON_MALARIA_FEVERS" value="false"/>', '<option name="NON_MALARIA_FEVERS" value="true"/>')


def vivax_nmf(s):
    return rep(nmf_on(s), '<clinical healthSystemMemory="6t">', '<clinical healthSystemMemory="6t">\n      ' + NMF)


PYROGEN_READ_ORDER = (18, 21, 24, 30, 28, 25, 13, 14, 26)


ES = "scenarioESTS.xml"
AGES = '<group lowerbound="0" value="{}"/><group lowerbound="5" value="{}"/>'
CLINICAL_NMF = ("<NonMalariaFevers><incidence>" + AGES.format(0.32, 0.18) + "</incidence>"
                "<prNeedTreatmentNMF>" + AGES.format(0.1, 0.05) + "</prNeedTreatmentNMF>"
                "<prNeedTreatmentMF>" + AGES.format(0.05, 0.02) + "</prNeedTreatmentMF></NonMalariaFevers>")
HS_NMF = ("<NonMalariaFevers><prTreatment>0.5</prTreatment><effectNegativeTest>1.2</effectNegativeTest>"
          "<effectPositiveTest>0.8</effectPositiveTest><effectNeed>1.5</effectNeed><effectInformal>0.9</effectInformal>"
          "<CFR>" + AGES.format(0.3, 0.1) + "</CFR><TreatmentEfficacy>0.6</TreatmentEfficacy></NonMalariaFevers>")


def es_nmf(clinical=CLINICAL_NMF, hs=HS_NMF):
    def transform(s):
        s = model_option("NON_MALARIA_FEVERS")(s)
        s = rep(s, '<clinical healthSystemMemory="14d"/>', f'<clinical healthSystemMemory="14d">{clinical}</clinical>')
        return rep(s, "</ClinicalOutcomes>", "</ClinicalOutcomes>" + hs)
    return transform


def es_change_hs(transform_body=lambda b: b):
    def transform(s):
        body = s[s.index("<healthSystem>") + len("<healthSystem>"):s.index("</healthSystem>")]
        change = f'<changeHS><timedDeployment time="0">{transform_body(body)}</timedDeployment></changeHS>'
        return rep(s, '<interventions name="No intervention"/>',
                   f'<interventions name="No intervention">{change}</interventions>')
    return transform


def section(name, start, end):
    text = read(name)
    i = text.index(start)
    return text[i:text.index(end, i) + len(end)]


def replace_element(start, end, new):
    def transform(s):
        i = s.index(start)
        j = s.index(end, i) + len(end)
        return s[:i] + new() + s[j:]
    return transform


def changehs_cfr_first_bound(s):
    i = s.index('lowerbound="0"', s.index("<CFR>"))
    return s[:i] + 'lowerbound="1"' + s[i + len('lowerbound="0"'):]


def changehs_moved(s, time, bad):
    i = s.index('<timedDeployment time="0">')
    j = s.index("</timedDeployment>", i) + len("</timedDeployment>")
    return s[:i] + bad(rep_first(s[i:j], 'time="0"', f'time="{time}"')) + s[j:]


def changehs_bad_timesteps(s):
    return rep_first(s, 'stage="blood" timesteps="1"', 'stage="blood" timesteps="0"')


def changehs_two_bad_out_of_order(s):
    i = s.index('<timedDeployment time="0">')
    j = s.index("</timedDeployment>", i) + len("</timedDeployment>")
    block = s[i:j]
    late = changehs_bad_timesteps(rep_first(block, 'time="0"', 'time="10"'))
    early = changehs_cfr_first_bound(rep_first(block, 'time="0"', 'time="5"'))
    return s[:i] + late + early + s[j:]


def changehs_two_valid_out_of_order(s):
    i = s.index('<timedDeployment time="0">')
    j = s.index("</timedDeployment>", i) + len("</timedDeployment>")
    block = s[i:j]
    late = rep_first(rep_first(block, 'time="0"', 'time="40"'), '<pSeekOfficialCareUncomplicated1 value="1"/>',
                     '<pSeekOfficialCareUncomplicated1 value="0.5"/>')
    early = rep_first(rep_first(block, 'time="0"', 'time="10"'), 'value="0.09189"', 'value="0.2"')
    return s[:i] + late + early + s[j:]


def dt5_section():
    return section("scenario1.xml", "<DecisionTree5Day", "</DecisionTree5Day>")


def severe_mda(s):
    s = rep_first(s, "<decisionTree>", '<decisionTree><severe><positive><treatPKPD schedule="AL_treat" '
                                       'dosage="AL_dosages"/></positive><negative>')
    s = rep_first(s, "</decisionTree>", "</negative></severe></decisionTree>")
    return rep(s, '<deploy coverage="0.85" time="1484"/>',
               '<deploy coverage="1" time="1484" repeatStep="1t" repeatEnd="1849t"/>')


DIELMO = "scenarioDecisionTree5DayDielmo.xml"
REPORT_80 = '<report outputNumber="80"/>'
DIELMO_TREAT = '<treatSimple durationLiver="0" durationBlood="1t"/>'
NO_TREATMENT = "<noTreatment/>"


def branches(name, attrs, positive, negative):
    return f"<{name} {attrs}><positive>{positive}</positive><negative>{negative}</negative></{name}>"


def age_switch(*groups):
    return "<age>" + "".join(f'<age lb="{lb}">{tree}</age>' for lb, tree in groups) + "</age>"


def report_outputs(*numbers):
    options = "".join(f'<option name="nCMDTReport" outputNumber="{n}" value="true"/>' for n in numbers)
    return lambda s: rep(s, "<SurveyOptions>", "<SurveyOptions>" + options)


def dielmo_extra(tree, *numbers):
    return lambda s: report_outputs(*numbers)(rep(s, REPORT_80, REPORT_80 + tree))


def dielmo_rare_outcome(tree):
    def transform(s):
        i = s.index('<outcome p="0.128">')
        j = s.index(NO_TREATMENT, i)
        return s[:j] + tree + s[j + len(NO_TREATMENT):]
    return transform


def uncomplicated_pair(first, second):
    return dielmo_extra("".join(branches("uncomplicated", f'memory="{m}"', '<report outputNumber="90"/>', NO_TREATMENT)
                                for m in (first, second)), 90)


def cohort_pair(first, second):
    def transform(s):
        pair = "".join(branches("cohort", f'component="{c}"', '<report outputNumber="90"/>', NO_TREATMENT)
                       for c in (first, second))
        s = rep(report_outputs(90)(s), "<caseType>", "<multiple>" + pair + "<caseType>")
        return rep_first(s, "</caseType>", "</caseType></multiple>")
    return transform


def wrap_cohort(component):
    def transform(s):
        s = rep(s, "<caseType>", f'<cohort component="{component}"><positive>{NO_TREATMENT}</positive><negative><caseType>')
        return rep_first(s, "</caseType>", "</caseType></negative></cohort>")
    return transform


def dt_deploy_expiring_cohort(s):
    s = rep(s, '<component id="monitoringCohort">\n        <recruitmentOnly/>',
            '<component id="monitoringCohort">\n        <recruitmentOnly/>\n        <subPopRemoval afterYears="0.1"/>')
    s = rep(s, "<caseType>", '<multiple><deploy component="monitoringCohort"/><caseType>')
    return rep_first(s, "</caseType>", "</caseType></multiple>")


def wrap_es_complicated(before, after):
    def transform(s):
        s = rep(s, "<complicated>", "<complicated>" + before)
        return rep(s, "</complicated>", after + "</complicated>")
    return transform


DAILY_PR_TWO_DAYS = "<dailyPrImmUCTS>0.2</dailyPrImmUCTS><dailyPrImmUCTS>0.8</dailyPrImmUCTS>"
CLINICAL_READ_ORDER = (17, 19, 38, 33)


INCIDENCE_READ_ORDER = (16, 5, 1, 3, 2, 4)


AF = "scenarioAvailabilityFilter.xml"
COPULA = "scenarioGaussianCopulaGamma.xml"


def second_entomology_species(s):
    i = s.index('<anopheles mosquito="gambiae_ss">')
    j = s.index("</anopheles>", i) + len("</anopheles>")
    block = s[i:j].replace('mosquito="gambiae_ss"', 'mosquito="funestus"').replace(
        'annualEIR="24.826144381650714"', 'annualEIR="10"')
    return s[:j] + block + s[j:]


def vector_element_in_non_vector(source, start, end):
    t = read(source)
    i = t.index(start)
    element = t[i:t.index(end, i) + len(end)]
    return lambda s: rep_first(s, "<human>", element + "<human>")


NHH = "scenarioNonHumanHosts.xml"
NHH_FUNESTUS = ('<anopheles mosquito="funestus">\n                <availabilityReduction initial="1.0"/>', "</anopheles>")


def second_species(s):
    s = second_entomology_species(s)
    i = s.index('<anophelesParams mosquito="gambiae_ss"')
    j = s.index("</anophelesParams>", i) + len("</anophelesParams>")
    return s[:j] + s[i:j].replace('mosquito="gambiae_ss"', 'mosquito="funestus"') + s[j:]


def duplicate_first_anopheles_params(s):
    i = s.index('<anophelesParams mosquito="gambiae_ss"')
    j = s.index("</anophelesParams>", i) + len("</anophelesParams>")
    return s[:j] + s[i:j] + s[j:]


def copula_in_run(s):
    return rep(s, 'time="2030-01-01" repeatStep="3y"', 'time="2005-01-01" repeatStep="3y"')


def const_first_species_availability(s):
    return rep(s, '<availability distr="gamma" CV="3"/>', '<availability distr="const"/>')


CHANGE_EIR_DAYS = re.compile(r'\s*<EIRDaily origin="\w+">[0-9.e-]+</EIRDaily>')
VECTOR_FORCED = "scenarioHetVecDailyEIR.xml"
VECTOR_CHANGE_EIR_REQUIRED_DAYS = 1276
NON_VECTOR_CHANGE_EIR_REQUIRED_DAYS = 561


IRS_DECAY = '<insecticideDecay L="0.15y" function="exponential"/>'
DECAY_VARIANTS = (
    ("hill", '<insecticideDecay L="0.15y" function="hill" k="2"/>'),
    ("weibull_increasing_cv",
     '<insecticideDecay L="0.15y" function="weibull" k="1.5" increasing="true" CV="0.5" initialEfficacy="0.8"/>'),
    ("emax", '<insecticideDecay function="emax" Emax="0.8" IC50="1.5" slope="2" initialConcentration="3">'
             '<decay L="0.15y" function="exponential"/></insecticideDecay>'),
    ("plus", '<insecticideDecay function="plus"><decay L="0.15y" function="linear"/>'
             '<decay L="0.1y" function="step"/></insecticideDecay>'),
    ("multiplies", '<insecticideDecay function="multiplies"><decay L="0.15y" function="smooth-compact" k="2"/>'
                   '<decay L="0.3y" function="exponential"/></insecticideDecay>'),
    ("minus", '<insecticideDecay function="minus"><decay L="0.15y" function="linear"/>'
              '<decay L="0.1y" function="step"/></insecticideDecay>'),
    ("operator_one_child", '<insecticideDecay function="minus"><decay L="0.15y" function="linear"/></insecticideDecay>'),
    ("emax_no_ic50", '<insecticideDecay function="emax" Emax="0.8" slope="2" initialConcentration="3">'
                     '<decay L="0.15y" function="exponential"/></insecticideDecay>'),
    ("emax_bad_slope", '<insecticideDecay function="emax" Emax="0.8" IC50="1.5" slope="0" initialConcentration="3">'
                       '<decay L="0.15y" function="exponential"/></insecticideDecay>'),
    ("no_l", '<insecticideDecay function="exponential"/>'),
)
AVAILABILITY_VARIANTS = (
    ("gamma_variance", '<availability distr="gamma" CV="2"/>', '<availability distr="gamma" variance="3"/>'),
    ("gamma_truncate", '<availability distr="gamma" CV="2"/>', '<availability distr="gamma" CV="2" truncate="5"/>'),
    ("cv_and_variance", '<availability distr="gamma" CV="2"/>', '<availability distr="gamma" CV="2" variance="3"/>'),
    ("neither_cv_nor_variance", '<availability distr="gamma" CV="2"/>', '<availability distr="gamma"/>'),
    ("const_nonzero_cv", '<availability distr="gamma" CV="2"/>', '<availability distr="const" CV="2"/>'),
)
IRS30 = "scenarioIRS30.xml"
IRS30_HOLE_RATE = '<holeRate mean="0.9" CV="0.946826741968" distr="lognormal"/>'


def keep_change_eir_days(n):
    def transform(s):
        start = s.index("<changeEIR>")
        days = list(CHANGE_EIR_DAYS.finditer(s, start, s.index("</changeEIR>", start)))
        assert len(days) > n
        return s[:days[n].start()] + s[days[-1].end():]
    return transform


def vector_change_eir(n):
    values = re.findall(r'<EIRDaily origin="\w+">([0-9.e-]+)</EIRDaily>', read("scenario12.xml"))
    days = "".join(f"<EIRDaily>{values[i % len(values)]}</EIRDaily>" for i in range(n))
    return lambda s: rep(s, '<interventions name="No Intervention" />',
                         '<interventions name="changeEIR"><changeEIR><timedDeployment eipDuration="10" time="0t">'
                         + days + "</timedDeployment></changeEIR></interventions>")


def keep_daily_values(n):
    def transform(s):
        start = s.index("<dailyValues>")
        values = list(re.finditer(r"\s*<value>[0-9.e-]+</value>", s[start:s.index("</dailyValues>", start)]))
        assert len(values) > n
        return s[:start + values[n].start()] + s[start + values[-1].end():]
    return transform


def second_daily_species(s):
    i = s.index('<anopheles mosquito="dummy_vector">')
    j = s.index("</anopheles>", i) + len("</anopheles>")
    block = rep(rep(s[i:j], 'mosquito="dummy_vector"', 'mosquito="dummy_vector_2"'), 'annualEIR="1"', 'annualEIR="2"')
    return s[:j] + block + s[j:]


def sugar_feeding(initial):
    return lambda s: rep(s, "</probDeathOvipositing>",
                         f'</probDeathOvipositing><probAdditionalDeathSugarFeeding initial="{initial}">'
                         '<decay function="exponential" L="0.1"/></probAdditionalDeathSugarFeeding>')


VEC_MONTHLY = "scenarioVecMonthly.xml"
SIMPLE_MPD = "scenarioSimpleMPDLarviciding.xml"
TRAP = "scenarioTrapTest.xml"
TRAP_ARABIENSIS = ('<description mosquito="arabiensis">', "</description>")


MA = "scenarioMonitoringAll.xml"
ITNS = "scenario2ITNs.xml"
MDA_TREE = ('<decisionTree>\n          <diagnostic diagnostic="RDT">',
            '</diagnostic>\n        </decisionTree>')
LEGACY_ACT = '<ACT name="legacy (emulate pre-32 treatment)">'


def mda_tree_in(before, after):
    def transform(s):
        s = rep(s, MDA_TREE[0], MDA_TREE[0].replace("<decisionTree>", "<decisionTree>" + before))
        return rep(s, MDA_TREE[1], MDA_TREE[1].replace("</decisionTree>", after + "</decisionTree>"))
    return transform


def mda_tree_cohort(component):
    return mda_tree_in(f'<cohort component="{component}"><positive>{NO_TREATMENT}</positive><negative>',
                       "</negative></cohort>")


def mda_tree_negative(node):
    return lambda s: rep(s, MDA_TREE[0] + """
            <positive>
              <treatPKPD schedule="AL_treat" dosage="AL_dosages"/>
            </positive>
            <negative>
              <noTreatment/>""", MDA_TREE[0] + """
            <positive>
              <treatPKPD schedule="AL_treat" dosage="AL_dosages"/>
            </positive>
            <negative>
              """ + node)


def triggered_by_treatment(*components, limits=""):
    ids = "".join(f'<component id="{c}"/>' for c in components)
    return lambda s: rep(s, LEGACY_ACT, LEGACY_ACT + f'<deploy p="0.5"{limits}>{ids}</deploy>')


def effective_gvi(s):
    return rep(s, '<deterrency value="0"/>',
               '<deterrency value="0.5"/><preprandialKillingEffect value="0.1"/><postprandialKillingEffect value="0.2"/>')


def continuous_windows(deploy, windows):
    return lambda s: rep(s, deploy, "".join(deploy.replace("/>", f' begin="{b}" end="{e}"/>') for b, e in windows))


def tbv_not_deployed(s):
    return rep(s, '<component id="TBV"/>\n', "")


def vaccine_first(vaccine):
    def transform(s):
        i = s.index(f'<component id="{vaccine}">')
        j = s.index("</component>", i) + len("</component>")
        moved = s[i:j]
        s = s[:i] + s[j:]
        k = s.index('<component id="TBV">')
        return s[:k] + moved + s[k:]
    return transform


pev_first = vaccine_first("PEV")


def with_clear_immunity(s):
    s = rep(s, '<component id="monitoringCohort">',
            '<component id="clearImmunity"><clearImmunity/></component><component id="monitoringCohort">')
    return rep(s, '<component id="monitoringCohort"/>',
               '<component id="monitoringCohort"/><component id="clearImmunity"/>')


def partial_stochastic_screen(s):
    s = rep(s, '<deploy coverage="1" time="0t" repeatStep="14t" repeatEnd="99t"/>',
            '<deploy coverage="0.7" time="0t" repeatStep="14t" repeatEnd="99t"/>')
    return rep(s, '<stochastic dens_50="50" specificity=".942"/>', '<stochastic dens_50="2000" specificity=".942"/>')


def only_removal(option):
    return lambda s: rep(s, '<subPopRemoval onFirstBout="true" onFirstTreatment="true" onFirstInfection="true"/>',
                         f'<subPopRemoval {option}="true"/>')


def without_tbv_efficacy(s):
    i = s.index("<TBV>")
    j = s.index("</TBV>", i)
    return s[:i] + re.sub(r"\s*<initialEfficacy [^>]*/>", "", s[i:j]) + s[j:]


PEV_S = '<restriction onLocus="x" toAllele="sensitive"/>'
PEV_R = '<restriction onLocus="x" toAllele="resistant"/>'
SOLO_LOCUS = '<locus name="solo"><allele name="only" initialFrequency="1" fitness="1"/></locus></parasiteGenetics>'


SOLO_FIRST = '<locus name="solo"><allele name="only" initialFrequency="1" fitness="1"/></locus>\n        <locus name="x">'


def vaccine_phenotype(name, restrictions, efficacy):
    return (f'<phenotype name="{name}">'
            + "".join(f'<restriction onLocus="{locus}" toAllele="{allele}"/>' for locus, allele in restrictions)
            + f'<initialEfficacy value="{efficacy}"/><initialEfficacy value="{efficacy}"/></phenotype>')


def with_pev_phenotypes(*phenotypes):
    def transform(s):
        i = s.index("<PEV>")
        j = s.index("</PEV>", i)
        k = s.index("<phenotype", i)
        return s[:k] + "".join(phenotypes) + s[j:]
    return transform


def two_loci_pev(*phenotypes):
    return lambda s: with_pev_phenotypes(*phenotypes)(rep_first(s, "</locus>", SECOND_LOCUS))


LOCUS_Y = """</locus>
        <locus name="y">
            <allele fitness="1" initialFrequency="0.6" name="a"/>
            <allele fitness="1" initialFrequency="0.4" name="b"/>
        </locus>"""
HRP2_LOST = [("hrp2", "deleted"), ("hrp2", "partial")]
PEV_TWO_LOCI_SPLIT = [
    vaccine_phenotype("s_present", [("x", "sensitive"), ("hrp2", "present")], 1.0),
    vaccine_phenotype("s_lost", [("x", "sensitive")] + HRP2_LOST, 1.0),
    vaccine_phenotype("r_present", [("x", "resistant"), ("hrp2", "present")], 0.0),
    vaccine_phenotype("r_lost", [("x", "resistant")] + HRP2_LOST, 0.0),
]


def pev_without_genotype_option(s):
    s = rep(s, '<option name="VACCINE_GENOTYPE" value="true"/>', '<option name="VACCINE_GENOTYPE" value="false"/>')
    i = s.index("<PEV>")
    j = s.index("</PEV>", i)
    k = s.index("<phenotype", i)
    return s[:k] + '<initialEfficacy value="1.0"/><initialEfficacy value="0.5"/>' + s[j:]


def gvi_in_non_vector(s):
    m = read(MA)
    i = m.index('<component id="GVI"')
    j = m.index("</component>", i) + len("</component>")
    return rep(s, '<component id="TBV">', m[i:j] + '<component id="TBV">')

def within(start, old, new):
    def transform(s):
        i = s.index(start)
        return s[:i] + rep_first(s[i:], old, new)
    return transform


LIFENET1_POST = ('<postprandialKillingEffect baseFactor="0.01838159" holeFactor="0" holeScalingFactor="0" '
                 'insecticideFactor="0.9816149" insecticideScalingFactor="0.4068023" interactionFactor="0"/>')
LIFENET_POST_LOGIT = ('<postprandialKillingEffectLogit baseFactor="-3.800727" holeFactor="-0.011861" '
                      'insecticideFactor="3.231888" interactionFactor="0.008622"/>')
GAMBIAE_PARAMS = '<anophelesParams mosquito="gambiae_ss">'


def irs_in_lifenet(fecundity=""):
    component = ('<component id="IRS"><IRS><initialInsecticide mean="118"/>'
                 '<insecticideDecay L="0.15" function="exponential"/><anophelesParams mosquito="flavirostris">'
                 '<deterrency insecticideFactor="0.12" insecticideScalingFactor="0.05"/>'
                 '<preprandialKillingEffect baseFactor="0.01" insecticideFactor="0.25" insecticideScalingFactor="0.008"/>'
                 '<postprandialKillingEffect baseFactor="0.01" insecticideFactor="0.5" insecticideScalingFactor="0.006"/>'
                 f'{fecundity}</anophelesParams></IRS></component>')
    deployment = ('<deployment><component id="IRS"/><timed><deploy coverage="0.5" time="2017-04-01"/>'
                  '<deploy coverage="0.5" time="2019-04-01"/></timed></deployment>')
    return lambda s: rep(rep(s, '<deployment name="Intervention cohort deployment">',
                             component + '<deployment name="Intervention cohort deployment">'),
                         "</human>\n  </interventions>", deployment + "</human>\n  </interventions>")


def vivax_with_component(component):
    def transform(s):
        i = s.index('<interventions name="no interventions">')
        j = s.index("</interventions>", i) + len("</interventions>")
        return (s[:i] + '<interventions name="one component"><human><component id="c">' + component
                + '</component><deployment><component id="c"/><timed><deploy coverage="0.5" time="2t"/></timed>'
                + "</deployment></human></interventions>" + s[j:])
    return transform


def condition_deploy_before_first_survey(s):
    return rep(s, '<deploy coverage="0.8" time="19t" repeatStep="1y" repeatEnd="20.027y"/>',
               '<deploy coverage="0.8" time="0t"/>\n'
               '          <deploy coverage="0.8" time="19t" repeatStep="1y" repeatEnd="20.027y"/>')


def condition_on_patent_infections(s):
    return rep(s, 'measure="nTreatments1" minValue="80"', 'measure="totalPatentInf" minValue="1"')


def nhh_modification_effect(intervention, old, new):
    def transform(s):
        i = s.index(f'<intervention name="{intervention}"')
        return s[:i] + rep_first(s[i:], old, new)
    return transform


def with_repeated_component(no_interventions, component):
    return lambda s: rep(s, no_interventions,
                         '<interventions name="one component"><human><component id="c">' + component
                         + '</component><deployment><component id="c"/><timed>'
                         + '<deploy coverage="0.5" time="2t" repeatStep="7t" repeatEnd="400t"/>'
                         + "</timed></deployment></human></interventions>")


CLEAR_LIVER = '<treatSimple durationLiver="-1t" durationBlood="0"/>'

BSV_ELT = ('<BSV><decay L="7.32" k="0.69" function="weibull"/><efficacyB value="10.0"/>'
           '<initialEfficacy value="1.0"/></BSV>')

TMSAT = "scenarioTriggeredMSAT.xml"
CTS_MA = '<continuous duringInit="false" period="30t">'
COHORT_MA = '<subPop id="monitoringCohort" number="1"/>'
MON_MA = '<monitoring name="All Monitoring Measures">'
AGE_GROUP_MA = '<ageGroup lowerbound="0">\n      <group upperbound="0.25"/>'
NHOST = '<option name="nHost" value="true"/>'


def survey_repeat_unreported_last(s):
    s = rep(s, "<surveyTime>365t</surveyTime>", '<surveyTime repeatStep="73t" repeatEnd="1000t">365t</surveyTime>')
    return rep(s, "<surveyTime>1825t</surveyTime>", '<surveyTime reported="false">1825t</surveyTime>')


ONE_ALLELE_FIRST = '<locus name="first"><allele name="only" initialFrequency="1" fitness="1"/></locus>\n    <locus name="mdr">'
MANY_GENOTYPES = ("</locus>"
                  + "".join(f'\n    <locus name="{locus}">'
                            + "".join(f'<allele name="{locus}{i}" initialFrequency="0.1" fitness="1"/>' for i in range(10))
                            + "</locus>" for locus in "ab"))
ONE_ALLELE_LAST = '</locus>\n    <locus name="solo"><allele name="only" initialFrequency="1" fitness="1"/></locus>'


V = "scenarioVivax.xml"
G = "scenarioGenotypes.xml"
M = "scenarioMSAT_HRP2.xml"
SURVEY_1T = '<surveyTime repeatStep="1y" repeatEnd="20.027y">1t</surveyTime>'
MONITORING_5 = '<monitoring name="Quarterly Surveys">'

GROUPS = {
    "registries": [
        Variant("genotypes_print", G, args=["--print-genotypes"]),
        Variant("genotypes_print_two_loci", G, lambda s: rep_first(s, "</locus>", SECOND_LOCUS),
                ["--print-genotypes"]),
        Variant("genotypes_print_molpairwise", "scenarioMolPairwise.xml", args=["--print-genotypes"]),
        Variant("genotypes_print_none", "scenario5.xml", args=["--print-genotypes"]),
        Variant("genotypes_print_one_allele_first", G, lambda s: rep(s, '<locus name="mdr">', ONE_ALLELE_FIRST),
                ["--print-genotypes"]),
        Variant("genotypes_print_one_allele_last", G, lambda s: rep_first(s, "</locus>", ONE_ALLELE_LAST),
                ["--print-genotypes"]),
        Variant("genotypes_print_pev_locus_order", "scenarioPEVLocusOrder.xml", args=["--print-genotypes"]),
        Variant("genotypes_print_many", G, lambda s: rep_first(s, "</locus>", MANY_GENOTYPES), ["--print-genotypes"]),
        Variant("genotypes_print_long_phenotype_name", G,
                lambda s: rep(s, '<phenotype name="resistant">', '<phenotype name="resistant to chloroquine">'),
                ["--print-genotypes"]),
        Variant("genotypes_print_unnamed_phenotype", G, lambda s: rep(s, '<phenotype name="resistant">', "<phenotype>"),
                ["--print-genotypes"]),
        Variant("genotypes_tracking_checkpoint", G, args=["--checkpoint"], runs=2),
        Variant("genotypes_initial_checkpoint", G, lambda s: rep(s, 'samplingMode="tracking"', 'samplingMode="initial"'),
                ["--checkpoint"], runs=2),
        Variant("genotypes_tracking_non_vector", "scenario5.xml",
                lambda s: rep(s, "</entomology>", "</entomology>\n  " + TRACKING)),
        Variant("genotypes_tracking_forced", G, lambda s: rep(s, '<entomology mode="dynamic"', '<entomology mode="forced"')),
        Variant("genotypes_freq_sum", G, lambda s: rep(s, 'name="resistant" initialFrequency="0.5"',
                                                         'name="resistant" initialFrequency="0.6"')),
        Variant("diagnostics_duplicate", G, lambda s: rep(s, '<diagnostic name="neonatal"', '<diagnostic name="standard"')),
        Variant("diagnostics_specificity", M, lambda s: rep(s, 'specificity=".942"', 'specificity="1.5"')),
        Variant("diagnostics_stochastic_zero_dens50", M,
                lambda s: rep(s, 'dens_50="50" specificity=".942"', 'dens_50="0" specificity="1.5"')),
        Variant("diagnostics_negative_density", G, lambda s: rep_first(s, 'minDensity="40"', 'minDensity="-1"')),
        Variant("diagnostics_garki_no_units", M, model_option("GARKI_DENSITY_BIAS")),
        Variant("diagnostics_garki_survey_diagnostic", G, model_option("GARKI_DENSITY_BIAS")),
        Variant("diagnostics_garki_detection_limit", "scenario5.xml", model_option("GARKI_DENSITY_BIAS")),
        Variant("diagnostics_limit_and_diagnostic", "scenario5.xml",
                lambda s: rep(s, '<surveys detectionLimit="40">', '<surveys detectionLimit="40" diagnostic="x">')),
        Variant("diagnostics_neither", G, lambda s: rep(s, '<surveys diagnostic="standard">', "<surveys>")),
        Variant("diagnostics_hrp2_monitoring", M, lambda s: rep(s, '<surveys diagnostic="standard">',
                                                              '<surveys diagnostic="RDT">')),
        Variant("diagnostics_false_positive_log_density", "scenarioPEV.xml",
                lambda s: rep(s, '<surveys diagnostic="microscopy">', '<surveys diagnostic="RDT">')),
        Variant("diagnostics_unknown_survey", G, lambda s: rep(s, '<surveys diagnostic="standard">',
                                                             '<surveys diagnostic="nope">')),
        Variant("diagnostics_unknown_intervention", M,
                lambda s: rep_first(s, '<diagnostic diagnostic="RDT">', '<diagnostic diagnostic="nope">')),
        Variant("diagnostics_unknown_neonatal", G, lambda s: rep(s, '<NeonatalMortality diagnostic="neonatal"/>',
                                                               '<NeonatalMortality diagnostic="nope"/>')),
        *(Variant(f"neonatal_diagnostic_{name}", ITNS,
                  lambda s, d=density: rep(s, '<deterministic minDensity="40"/>', f'<deterministic minDensity="{d}"/>'))
          for name, density in (("never", "1e12"), ("any", "0.001"))),
        Variant("diagnostics_detection_limit", "scenario5.xml"),
        Variant("diagnostics_detection_limit_nodeprec", "scenario5.xml", args=["--no-deprecation-warnings"]),
        Variant("diagnostics_analysis_no_22", "scenario5.xml", lambda s: rep(s, 'analysisNo="99"', 'analysisNo="22"')),
        Variant("diagnostics_hrp2_msat", M),
        Variant("treatments_zero_steps", "scenario5.xml",
                lambda s: rep_first(s, '<clearInfections stage="both" timesteps="-1"/>',
                                    '<clearInfections stage="both" timesteps="0"/>')),
        Variant("treatments_liver_twice", "scenario5.xml",
                lambda s: rep_first(s, '<clearInfections stage="both" timesteps="-1"/>',
                                    '<clearInfections stage="both" timesteps="-1"/>'
                                    '<clearInfections stage="liver" timesteps="1"/>')),
    ],
    "vivax": [
        Variant("plain", V),
        Variant("lsd_neg", V, with_lsd(vivax_lsd(), "-1t")),
        Variant("lsd_pos", V, with_lsd(vivax_lsd(ignore="true"), "1t")),
        Variant("lsd_eff1", V, with_lsd(vivax_lsd(eff="1"), "5d")),
        Variant("lsd_puse", V, with_lsd(vivax_lsd(puse="0.5"))),
        Variant("lsd_puse_nodeprec", V, with_lsd(vivax_lsd(puse="0.5")), ["--no-deprecation-warnings"]),
        Variant("lsd_puse_conflict", V, with_lsd(vivax_lsd(puse="0.5"), "-1t")),
        Variant("changehs_same", V, with_change_hs(vivax_lsd(puse="0.7"), with_lsd(vivax_lsd(), "-1t"))),
        Variant("changehs_same_checkpoint", V, with_change_hs(vivax_lsd(puse="0.7"), with_lsd(vivax_lsd(), "-1t")),
                ["--checkpoint"], runs=2),
        Variant("changehs_diff", V, with_change_hs(vivax_lsd(p_no="0.4"), with_lsd(vivax_lsd(), "-1t"))),
        Variant("changehs_from_none", V, with_change_hs(vivax_lsd(p_no="0.4"))),
        Variant("changehs_diff_continuous", V,
                lambda s: with_change_hs(vivax_lsd(p_no="0.4"), with_lsd(vivax_lsd(), "-1t"))(
                    rep(s, '<SurveyOptions>', '<continuous period="1t"><option name="input EIR" value="true"/>'
                                              '</continuous><SurveyOptions>'))),
        Variant("clin_b1j", V, clin_option("B1j")),
        Variant("clin_bad", V, clin_option("C1j")),
        Variant("second_release", V, second_release("0.4")),
        Variant("second_release_all", V, second_release("1")),
        Variant("latentp_bad", V, lambda s: rep(s, 'latentp="10d"', 'latentp="abc"')),
        Variant("latentp_steps", V, lambda s: rep(s, 'latentp="10d"', 'latentp="3t"')),
        Variant("no_vivax", V, lambda s: drop_element(s, "<vivax>", "</vivax>")),
        Variant("report_n_transmit", V, lambda s: rep(s, '<option name="nTransmit" value="false"/>',
                                                     '<option name="nTransmit" value="true"/>')),
    ],
    "pkpd": [
        Variant("conversion_three_comp", G, with_drugs(DHA, artesunate(), piperaquine())),
        Variant("conversion_three_comp_checkpoint", G, with_drugs(DHA, artesunate(), piperaquine()), ["--checkpoint"],
                runs=2),
        Variant("checkpoint_fewer_drugs_on_resume", G,
                lambda s: drugs_in_warmup_without_by_drug_measures(with_drugs(DHA, artesunate(), piperaquine())(s)),
                ["--checkpoint"], runs=2, before_run=resume_with_genotypes_drugs_only),
        Variant("conversion_three_comp_print", G, with_drugs(DHA, artesunate(), piperaquine()), ["--print-genotypes"]),
        Variant("conversion_ic50_cv", G, with_ic50_cv(with_drugs(DHA, artesunate(), piperaquine()))),
        Variant("conversion_ic50_cv_correlation_half", G,
                with_ic50_cv(with_drugs(DHA, artesunate("0.5"), piperaquine()))),
        Variant("conversion_ic50_cv_correlation_zero", G,
                with_ic50_cv(with_drugs(DHA, artesunate("0"), piperaquine()))),
        Variant("print_two_loci", G, lambda s: rep_first(s, "</locus>", SECOND_LOCUS), ["--print-genotypes"]),
        Variant("drug_twice", G, duplicate_cq),
        Variant("metabolite_after_parent", G, with_drugs(artesunate(), DHA, piperaquine())),
        Variant("metabolite_missing", G, with_drugs(artesunate(), piperaquine())),
        Variant("conversion_with_compartment2", G, with_drugs(DHA, artesunate(compartment2=True), piperaquine())),
        Variant("ic50_correlation_bad", G, with_drugs(DHA, artesunate("1.5"), piperaquine())),
        Variant("compartment2_without_k_a", G, with_drugs(DHA, artesunate(), piperaquine(k_a=False))),
        Variant("compartment3_without_compartment2", G, with_drugs(DHA, artesunate(), piperaquine(compartment2=False))),
        Variant("k_a_without_compartment2", G, lambda s: rep(s, "<half_life>30.006</half_life>",
                                                            '<half_life>30.006</half_life><k_a mean="1"/>')),
        Variant("phenotype_unknown_allele", G, lambda s: rep(s, SENSITIVE, SENSITIVE.replace("sensitive", "nope"))),
        Variant("phenotype_locus_only_second", G, lambda s: rep(s, RESISTANT, RESISTANT.replace('"mdr"', '"x"'))),
        Variant("phenotype_locus_only_first", G, lambda s: rep(rep_first(s, "</locus>", SECOND_LOCUS), SENSITIVE,
                                                              SENSITIVE + '<restriction onLocus="hrp2" '
                                                                          'toAllele="present"/>')),
        Variant("phenotype_ambiguous", G, lambda s: rep(s, RESISTANT, SENSITIVE)),
        Variant("phenotype_too_restrictive", G, lambda s: rep(
            rep(rep_first(s, "</locus>", SECOND_LOCUS), SENSITIVE,
                SENSITIVE + '<restriction onLocus="hrp2" toAllele="present"/>'),
            RESISTANT, RESISTANT + '<restriction onLocus="hrp2" toAllele="present"/>')),
        Variant("phenotypes_without_restrictions", G, lambda s: rep(rep(s, SENSITIVE, ""), RESISTANT, "")),
        Variant("dosage_first_bound", G, lambda s: rep(s, '<bodymass lowerbound="0" dose_mult="5"/>',
                                                      '<bodymass lowerbound="1" dose_mult="5"/>')),
        Variant("dosage_order", G, lambda s: rep(s, '<bodymass lowerbound="10" dose_mult="20"/>',
                                                '<bodymass lowerbound="4" dose_mult="20"/>')),
        Variant("unknown_drug", G, lambda s: rep(s, '<medicate drug="CQ" hour="0" mg="10"/>',
                                                '<medicate drug="XX" hour="0" mg="10"/>')),
        Variant("unknown_schedule", G, lambda s: rep(s, '<treatPKPD schedule="CQ_3_dose"',
                                                    '<treatPKPD schedule="nope"')),
        Variant("unknown_dosage", G, lambda s: rep(s, 'dosage="CQ"/>', 'dosage="nope"/>')),
        Variant("no_pharmacology", G, lambda s: drop_element(s, "<pharmacology>", "</pharmacology>")),
        Variant("intervention_unknown_schedule", "scenarioCohort.xml",
                lambda s: rep(s, '<component id="MDA">\n        <treatPKPD schedule="MQ1"',
                              '<component id="MDA">\n        <treatPKPD schedule="nope"')),
        Variant("intervention_checkpoint", "scenarioCohort.xml", args=["--checkpoint"], runs=2),
        Variant("models_checkpoint", "scenarioPkPdModels.xml", args=["--checkpoint"], runs=2),
    ],
    "pathogenesis": [
        Variant("vivax_nmf", V, vivax_nmf),
        Variant("vivax_nmf_checkpoint", V, vivax_nmf, ["--checkpoint"], runs=2),
        Variant("vivax_nmf_no_element", V, nmf_on),
        Variant("falciparum_nmf_no_element", "scenario5.xml", model_option("NON_MALARIA_FEVERS")),
        Variant("falciparum_nmf_no_element_latentp_bad", "scenario5.xml",
                lambda s: rep(model_option("NON_MALARIA_FEVERS")(s), 'latentp="3t"', 'latentp="abc"')),
        Variant("mueller_checkpoint", "scenario10.xml", args=["--checkpoint"], runs=2),
        Variant("predetermined_checkpoint", "scenario9.xml", args=["--checkpoint"], runs=2),
        Variant("pyrogen_nmf_checkpoint", "scenarioNonHumanHosts.xml", args=["--checkpoint"], runs=2),
    ] + [
        Variant(f"pyrogen_no_param_{n}", "scenario5.xml", lambda s, n=n: drop_parameter(s, n))
        for n in PYROGEN_READ_ORDER
    ] + [
        Variant(f"pyrogen_no_params_{m}_{n}", "scenario5.xml", lambda s, m=m, n=n: drop_parameter(drop_parameter(s, m), n))
        for m, n in zip(PYROGEN_READ_ORDER, PYROGEN_READ_ORDER[1:])
    ] + [
        Variant(f"mueller_no_param_{n}", "scenario10.xml", lambda s, n=n: drop_parameter(s, n)) for n in (31, 32)
    ] + [
        Variant("mueller_no_params_31_32", "scenario10.xml", lambda s: drop_parameter(drop_parameter(s, 31), 32)),
        Variant("mueller_no_params_30_31", "scenario10.xml", lambda s: drop_parameter(drop_parameter(s, 30), 31)),
        Variant("predetermined_and_mueller", "scenario9.xml", model_option("MUELLER_PRESENTATION_MODEL")),
        Variant("mueller_and_predetermined", "scenario10.xml", model_option("PREDETERMINED_EPISODES")),
        Variant("falciparum_nmf_no_element_no_param_18", "scenario5.xml",
                lambda s: drop_parameter(model_option("NON_MALARIA_FEVERS")(s), 18)),
    ],
    "clinical": [
        Variant("io_plain", "scenario5.xml"),
        Variant("io_nodeprec", "scenario5.xml", args=["--no-deprecation-warnings"]),
        Variant("io_checkpoint", "scenario5.xml", args=["--checkpoint"], runs=2),
        Variant("dt5_checkpoint", "scenario1.xml", args=["--checkpoint"], runs=2),
        Variant("es_checkpoint", ES, args=["--checkpoint"], runs=2),
        Variant("io_cfr_pf_use_hospital", "scenario5.xml", model_option("CFR_PF_USE_HOSPITAL")),
        Variant("es_nmf", ES, es_nmf()),
        Variant("es_nmf_checkpoint", ES, es_nmf(), ["--checkpoint"], runs=2),
        Variant("es_nmf_no_need_treatment", ES, es_nmf(clinical=CLINICAL_NMF[:CLINICAL_NMF.index("<prNeed")]
                                                       + "</NonMalariaFevers>")),
        Variant("es_nmf_no_hs_element", ES, es_nmf(hs="")),
        Variant("es_changehs_daily_pr", ES, es_change_hs(lambda b: rep(b, "<dailyPrImmUCTS>1</dailyPrImmUCTS>",
                                                                       DAILY_PR_TWO_DAYS))),
        Variant("es_changehs_daily_pr_checkpoint", ES,
                es_change_hs(lambda b: rep(b, "<dailyPrImmUCTS>1</dailyPrImmUCTS>", DAILY_PR_TWO_DAYS)),
                ["--checkpoint"], runs=2),
        Variant("es_changehs_same", ES, es_change_hs()),
        Variant("es_changehs_case_duration", ES, es_change_hs(
            lambda b: rep(b, "<uncomplicatedCaseDuration>3</uncomplicatedCaseDuration>",
                          "<uncomplicatedCaseDuration>9</uncomplicatedCaseDuration>"))),
        Variant("es_changehs_wrong_section", ES,
                es_change_hs(replace_element("<EventScheduler>", "</EventScheduler>", dt5_section))),
        Variant("es_wrong_section", ES, replace_element("<EventScheduler>", "</EventScheduler>", dt5_section)),
        Variant("es_io_section", ES, replace_element(
            "<EventScheduler>", "</EventScheduler>",
            lambda: section("scenario5.xml", '<ImmediateOutcomes name="Tanzania ACT">', "</ImmediateOutcomes>"))),
        Variant("es_5_day", "scenario5.xml", model_option("CLINICAL_EVENT_SCHEDULER")),
        Variant("es_treat_het", ES, model_option("TREAT_HET")),
        Variant("es_daily_pr_sum", ES, lambda s: rep(s, "<dailyPrImmUCTS>1</dailyPrImmUCTS>",
                                                    "<dailyPrImmUCTS>0.5</dailyPrImmUCTS>")),
        Variant("es_risk_duration", ES, lambda s: rep(s, "<complicatedRiskDuration>6</complicatedRiskDuration>",
                                                     "<complicatedRiskDuration>7</complicatedRiskDuration>")),
        Variant("io_changehs_wrong_section", "scenario4.xml",
                replace_element('<ImmediateOutcomes name="Test HS">', "</ImmediateOutcomes>", dt5_section)),
        Variant("dt5_wrong_section", "scenario1.xml",
                replace_element("<DecisionTree5Day", "</DecisionTree5Day>",
                                lambda: section(ES, "<EventScheduler>", "</EventScheduler>"))),
        Variant("dt_intervention_severe_node", "scenarioMSAT.xml", severe_mda),
        Variant("io_bad_drug", "scenario5.xml", lambda s: rep_first(s, 'firstLine="', 'firstLine="XX')),
        Variant("dt5_uncomplicated_memory", "scenarioDecisionTree5DayDielmo.xml",
                lambda s: rep_first(s, "<uncomplicated>", '<uncomplicated memory="2t">')),
        Variant("io_changehs_bad_timesteps", "scenario4.xml",
                lambda s: rep_first(s, 'stage="blood" timesteps="1"', 'stage="blood" timesteps="0"')),
        Variant("io_changehs_bad_cfr", "scenario4.xml", changehs_cfr_first_bound),
        Variant("io_changehs_two_bad_out_of_order", "scenario4.xml", changehs_two_bad_out_of_order),
        Variant("io_changehs_unknown_component", "scenario4.xml",
                lambda s: rep(s, '<AQ name="clear blood-stage infections">',
                              '<AQ name="clear blood-stage infections"><deploy><component id="no_such_component"/>'
                              '</deploy>')),
        Variant("io_changehs_bad_after_end", "scenario4.xml",
                lambda s: changehs_moved(s, "1000", changehs_bad_timesteps)),
        Variant("io_changehs_two_out_of_order", "scenario4.xml", changehs_two_valid_out_of_order),
        Variant("io_changehs_two_out_of_order_checkpoint", "scenario4.xml", changehs_two_valid_out_of_order,
                ["--checkpoint"], runs=2),
        Variant("io_changehs_sample_interpolations", "scenario4.xml", args=["--sample-interpolations"]),
        Variant("io_changehs_sample_interpolations_late", "scenario4.xml",
                lambda s: changehs_moved(s, "1000", lambda b: b), ["--sample-interpolations"]),
        Variant("io_changehs_sample_interpolations_checkpoint", "scenario4.xml",
                changehs_two_valid_out_of_order, ["--sample-interpolations", "--checkpoint"], runs=2),
        Variant("es_changehs_sample_interpolations", ES, lambda s: es_change_hs()(es_nmf()(s)),
                ["--sample-interpolations"]),
        Variant("io_missing_treatment_action", "scenario5.xml", lambda s: rep(s, 'inpatient="QN"', 'inpatient="SP"')),
        Variant("hs_memory_bad", "scenario5.xml", lambda s: rep(s, 'healthSystemMemory="6"', 'healthSystemMemory="abc"')),
        Variant("hs_memory_bad_no_param_17", "scenario5.xml",
                lambda s: drop_parameter(rep(s, 'healthSystemMemory="6"', 'healthSystemMemory="abc"'), 17)),
    ] + [
        Variant(f"io_no_param_{n}", "scenario5.xml", lambda s, n=n: drop_parameter(s, n)) for n in (17, 19)
    ] + [
        Variant("io_no_params_17_19", "scenario5.xml", lambda s: drop_parameter(drop_parameter(s, 17), 19)),
    ] + [
        Variant(f"es_no_param_{n}", ES, lambda s, n=n: drop_parameter(s, n)) for n in CLINICAL_READ_ORDER
    ] + [
        Variant(f"es_no_params_{m}_{n}", ES, lambda s, m=m, n=n: drop_parameter(drop_parameter(s, m), n))
        for m, n in zip(CLINICAL_READ_ORDER, CLINICAL_READ_ORDER[1:])
    ],
    "decision-trees": [
        Variant("dielmo_plain", DIELMO),
        Variant("dielmo_checkpoint", DIELMO, args=["--checkpoint"], runs=2),
        Variant("infection_origin", "scenarioInfectionOrigin.xml",
                lambda s: rep_first(s, '<treatSimple durationLiver="0" durationBlood="1t"/>',
                                    "<infectionOrigin><imported><noTreatment/></imported><introduced>"
                                    '<treatSimple durationLiver="0" durationBlood="1t"/></introduced><indigenous>'
                                    '<treatSimple durationLiver="0" durationBlood="1t"/></indigenous></infectionOrigin>')),
        Variant("age", DIELMO, dielmo_extra(age_switch((0, '<report outputNumber="81"/>'),
                                                       (5, '<report outputNumber="82"/>')), 81, 82)),
        Variant("report_default_output_number", DIELMO, dielmo_extra("<report/>", 91)),
        Variant("age_first_bound", DIELMO, dielmo_extra(age_switch((1, NO_TREATMENT), (5, NO_TREATMENT)))),
        Variant("age_order", DIELMO, dielmo_extra(age_switch((0, NO_TREATMENT), (5, NO_TREATMENT), (5, NO_TREATMENT)))),
        Variant("cohort", "scenarioCohort.xml", wrap_cohort("cohort")),
        Variant("cohort_unknown_component", "scenarioCohort.xml", wrap_cohort("nope")),
        Variant("es_severe", ES, wrap_es_complicated(f"<severe><positive>{NO_TREATMENT}</positive><negative>",
                                                     "</negative></severe>")),
        Variant("es_case_type_under_severe", ES, wrap_es_complicated(
            "<severe><positive><caseType><firstLine>", f"</firstLine><secondLine>{NO_TREATMENT}</secondLine></caseType>"
                                                       f"</positive><negative>{NO_TREATMENT}</negative></severe>")),
        Variant("es_case_type_complicated", ES, wrap_es_complicated(
            "<caseType><firstLine>", f"</firstLine><secondLine>{NO_TREATMENT}</secondLine></caseType>")),
        Variant("case_type_intervention", DIELMO, dielmo_extra(
            f"<caseType><firstLine>{NO_TREATMENT}</firstLine><secondLine>{NO_TREATMENT}</secondLine></caseType>")),
        Variant("random_sum", DIELMO, lambda s: rep(s, '<outcome p="0.128">', '<outcome p="0.028">')),
        Variant("unknown_diagnostic", DIELMO, lambda s: rep(s, '<diagnostic diagnostic="standard">',
                                                           '<diagnostic diagnostic="nope">')),
        Variant("unknown_diagnostic_and_random_sum", DIELMO, lambda s: rep(
            rep(s, '<outcome p="0.128">', '<outcome p="0.028">'), '<diagnostic diagnostic="standard">',
            '<diagnostic diagnostic="nope">')),
        Variant("unknown_diagnostic_and_bad_child", DIELMO, lambda s: rep(
            rep(s, '<report outputNumber="3"/>', '<random><outcome p="0.5"><noTreatment/></outcome></random>'),
            '<diagnostic diagnostic="standard">', '<diagnostic diagnostic="nope">')),
        Variant("age_order_and_bad_child", DIELMO, dielmo_extra(age_switch(
            (0, NO_TREATMENT), (5, '<random><outcome p="0.5"><noTreatment/></outcome></random>'), (5, NO_TREATMENT)))),
        Variant("treat_simple_negative", DIELMO, lambda s: rep(s, DIELMO_TREAT, DIELMO_TREAT.replace('"1t"', '"-2t"'))),
        Variant("treat_simple_format", DIELMO, lambda s: rep(s, DIELMO_TREAT, DIELMO_TREAT.replace('"1t"', '"abc"'))),
        Variant("dedupe_uncomplicated_memory_0_1", DIELMO, uncomplicated_pair("0t", "1t")),
        Variant("dedupe_uncomplicated_memory_0_0", DIELMO, uncomplicated_pair("0t", "0t")),
        Variant("dedupe_uncomplicated_memory_1_1", DIELMO, uncomplicated_pair("1t", "1t")),
        Variant("dedupe_treat_simple_blood_1_5", DIELMO,
                dielmo_rare_outcome(DIELMO_TREAT.replace('"1t"', '"5t"'))),
        Variant("dedupe_treat_simple_blood_5_5", DIELMO, lambda s: dielmo_rare_outcome(
            DIELMO_TREAT.replace('"1t"', '"5t"'))(rep(s, DIELMO_TREAT, DIELMO_TREAT.replace('"1t"', '"5t"')))),
        Variant("dedupe_treat_simple_blood_1_1", DIELMO, dielmo_rare_outcome(DIELMO_TREAT)),
        Variant("dedupe_cohort_cohort_mda", "scenarioCohort.xml", cohort_pair("cohort", "MDA")),
        Variant("dedupe_cohort_cohort_cohort", "scenarioCohort.xml", cohort_pair("cohort", "cohort")),
        Variant("dedupe_cohort_mda_mda", "scenarioCohort.xml", cohort_pair("MDA", "MDA")),
        Variant("unterminated", DIELMO, lambda s: rep_first(s, NO_TREATMENT, "")),
        Variant("multiple_mixed_order", DIELMO, dielmo_extra(
            '<report outputNumber="92"/>' + DIELMO_TREAT
            + branches("uncomplicated", 'memory="1t"', '<report outputNumber="91"/>', NO_TREATMENT)
            + '<report outputNumber="93"/>', 91, 92, 93)),
        Variant("treat_pkpd_delay_dedupe", "scenarioMSAT.xml", lambda s: rep(
            s, '<treatPKPD schedule="AS_treat" dosage="AS_dosages" delay_h="24"/>',
            '<treatPKPD schedule="AS_treat" dosage="AS_dosages"/>')),
    ],
    "transmission": [
        Variant("vector_plain", AF),
        Variant("vector_checkpoint", AF, args=["--checkpoint"], runs=2),
        Variant("vector_print_eir", AF, args=["--print-EIR"]),
        Variant("non_vector_print_eir", "scenario5.xml", args=["--print-EIR"]),
        Variant("life_cycle", AF, model_option("VECTOR_LIFE_CYCLE_MODEL")),
        Variant("non_vector_simple_mpd", "scenario5.xml", model_option("VECTOR_SIMPLE_MPD_MODEL")),
        Variant("non_vector_life_cycle", "scenario5.xml", model_option("VECTOR_LIFE_CYCLE_MODEL")),
        Variant("non_vector_scaled_print_eir", "scenarioTriggeredMSAT.xml", args=["--print-EIR"]),
        Variant("mass_action_het_first", AF, model_option("NEGATIVE_BINOMIAL_MASS_ACTION")),
        Variant("mass_action_het_second", AF,
                lambda s: const_first_species_availability(model_option("NEGATIVE_BINOMIAL_MASS_ACTION")(s))),
        Variant("mass_action_het_and_life_cycle", AF,
                lambda s: model_option("VECTOR_LIFE_CYCLE_MODEL")(model_option("NEGATIVE_BINOMIAL_MASS_ACTION")(s))),
        Variant("filter_percentile_101", AF, lambda s: rep_first(s, 'maxAvailability="100" time="2005-01-01"/>',
                                                                'maxAvailability="101" time="2005-01-01"/>')),
        Variant("copula_deployed", COPULA, copula_in_run),
        Variant("copula_deployed_checkpoint", COPULA, copula_in_run, ["--checkpoint"], runs=2),
        Variant("copula_deployed_two_species", COPULA, lambda s: second_species(copula_in_run(s))),
        Variant("copula_two_species_not_deployed", COPULA, second_species),
        Variant("vector_change_eir", VECTOR_FORCED, vector_change_eir(VECTOR_CHANGE_EIR_REQUIRED_DAYS + 124)),
        Variant("vector_change_eir_exact_days", VECTOR_FORCED, vector_change_eir(VECTOR_CHANGE_EIR_REQUIRED_DAYS)),
        *(Variant(f"availability_{name}", AF, lambda s, old=old, new=new: rep(s, old, new))
          for name, old, new in AVAILABILITY_VARIANTS),
        *(Variant(f"annual_eir_missing_{name}", scenario, lambda s, eir=eir: rep(s, f'annualEIR="{eir}" ', ""),
                  ["--print-EIR"])
          for name, scenario, eir in (("first_of_three", AF, "24.826144381650714"),
                                      ("second_of_three", AF, "77.00628873180102"),
                                      ("last_of_three", AF, "223.38512656454782"),
                                      ("single", "scenarioVecTest.xml", "178.60558666831946"))),
        Variant("mosq_prob_biting_variance", AF,
                lambda s: rep_first(s, '<mosqProbBiting mean="0.95" variance="0"/>',
                                    '<mosqProbBiting mean="0.9" variance="0.005"/>')),
        Variant("itn_hole_rate_variance", IRS30, lambda s: rep(s, IRS30_HOLE_RATE, IRS30_HOLE_RATE.replace(
            'CV="0.946826741968"', 'variance="0.5"'))),
        Variant("itn_hole_rate_gamma", IRS30, lambda s: rep(s, IRS30_HOLE_RATE, IRS30_HOLE_RATE.replace(
            'distr="lognormal"', 'distr="gamma"'))),
        Variant("species_params_duplicate", IRS30, duplicate_first_anopheles_params),
        Variant("species_params_unknown", IRS30, lambda s: rep_first(s, '<anophelesParams mosquito="gambiae_ss">',
                                                                      '<anophelesParams mosquito="nope">')),
        Variant("species_params_missing", IRS30, second_entomology_species),
        Variant("species_params_unknown_irs", IRS30, lambda s: rep(
            s, '<insecticideDecay L="0.15y" function="exponential"/>\n          <anophelesParams mosquito="gambiae_ss">',
            '<insecticideDecay L="0.15y" function="exponential"/>\n          <anophelesParams mosquito="nope">')),
        Variant("species_params_unknown_gvi", "scenarioTriggeredVectors.xml", lambda s: rep(
            s, '<decay L="4y" function="exponential"/>\n          <anophelesParams mosquito="gambiae_ss">',
            '<decay L="4y" function="exponential"/>\n          <anophelesParams mosquito="nope">')),
        Variant("annual_eir_tie", AF, lambda s: rep(s, 'annualEIR="77.00628873180102"', 'annualEIR="24.826144381650714"'),
                ["--print-EIR"]),
        Variant("fourier_rotate_angle", AF,
                lambda s: rep_first(s, '<fourierSeries EIRRotateAngle="0">', '<fourierSeries EIRRotateAngle="0.5">')),
        Variant("monthly_rotate_angle", VEC_MONTHLY,
                lambda s: rep(s, '<monthlyValues smoothing="fourier">',
                              '<monthlyValues smoothing="fourier" EIRRotateAngle="0.5">')),
        Variant("non_human_host_fecundity", AF,
                lambda s: rep_first(s, '<mosqProbResting value="0.99"/>',
                                    '<mosqProbResting value="0.99"/><hostFecundityFactor value="0.5"/>')),
        Variant("simple_mpd_missing", SIMPLE_MPD, lambda s: drop_element(s, "<simpleMPD>", "</simpleMPD>")),
        *(Variant(f"simple_mpd_{name}", SIMPLE_MPD, lambda s, old=old, new=new: rep_first(s, old, new))
          for name, old, new in (("duration_zero", '<developmentDuration value="11"/>', '<developmentDuration value="0"/>'),
                                 ("survival_above_one", '<developmentSurvival value="0.6"/>',
                                  '<developmentSurvival value="1.5"/>'),
                                 ("eggs_zero", '<femaleEggsLaidByOviposit value="50"/>',
                                  '<femaleEggsLaidByOviposit value="0"/>'))),
        Variant("monthly_no_smoothing_dynamic", VEC_MONTHLY,
                lambda s: rep(s, '<monthlyValues smoothing="fourier">', '<monthlyValues smoothing="none">')),
        Variant("rest_duration_too_long", VEC_MONTHLY,
                lambda s: rep(s, '<mosqRestDuration value="3"/>', '<mosqRestDuration value="6"/>')),
        Variant("daily_values_dynamic", VECTOR_FORCED,
                lambda s: rep(s, '<entomology mode="forced"', '<entomology mode="dynamic"')),
        Variant("daily_values_short", VECTOR_FORCED, keep_daily_values(300)),
        Variant("daily_values_two_species", VECTOR_FORCED, second_daily_species, ["--print-EIR"]),
        Variant("vector_pop_sugar_feeding", VEC_MONTHLY, sugar_feeding("0.3")),
        Variant("vector_pop_sugar_feeding_below_minus_one", VEC_MONTHLY, sugar_feeding("-1.5")),
        *(Variant(f"vector_pop_{name}", VEC_MONTHLY, lambda s, old=old, new=new: rep(s, old, new))
          for name, old, new in (("emergence_above_one", '<emergenceReduction initial="0.6">',
                                  '<emergenceReduction initial="1.5">'),
                                 ("seeking_below_minus_one", '<seekingDeathRateIncrease initial="-1">',
                                  '<seekingDeathRateIncrease initial="-1.5">'),
                                 ("death_ovipositing_above_one", '<probDeathOvipositing initial="0.8">',
                                  '<probDeathOvipositing initial="1.2">'),
                                 ("unknown_species", '<anopheles mosquito="gambiae_ss">\n            <emergenceReduction initial="-3">',
                                  '<anopheles mosquito="nosuch">\n            <emergenceReduction initial="-3">'))),
        Variant("trap_unknown_species", TRAP,
                lambda s: rep(s, '<description mosquito="funestus">', '<description mosquito="nosuch">')),
        Variant("trap_species_missing", TRAP, lambda s: drop_element(s, *TRAP_ARABIENSIS)),
        Variant("trap_unnamed_species_missing", TRAP,
                lambda s: drop_element(rep(s, '<intervention name="Odour baited traps">', "<intervention>"),
                                       *TRAP_ARABIENSIS)),
        Variant("change_eir_eip_changed", "scenario12.xml",
                lambda s: rep(s, 'eipDuration="10" time="0t"', 'eipDuration="12" time="0t"')),
        Variant("change_eir_one_day_short", "scenario12.xml",
                keep_change_eir_days(NON_VECTOR_CHANGE_EIR_REQUIRED_DAYS - 1)),
        Variant("vector_change_eir_one_day_short", VECTOR_FORCED,
                vector_change_eir(VECTOR_CHANGE_EIR_REQUIRED_DAYS - 1)),
        Variant("vector_change_eir_two_species", VECTOR_FORCED,
                lambda s: vector_change_eir(VECTOR_CHANGE_EIR_REQUIRED_DAYS)(second_daily_species(s))),
        Variant("vector_pop_checkpoint", VEC_MONTHLY, args=["--checkpoint"], runs=2),
        Variant("trap_checkpoint", TRAP, args=["--checkpoint"], runs=2),
        Variant("nhh_checkpoint", NHH, args=["--checkpoint"], runs=2),
        Variant("vector_pop_non_vector", "scenario5.xml",
                vector_element_in_non_vector(VEC_MONTHLY, "<vectorPop>", "</vectorPop>")),
        Variant("trap_non_vector", "scenario5.xml",
                vector_element_in_non_vector(TRAP, "<vectorTrap>", "</vectorTrap>")),
        Variant("nhh_modification_non_vector", "scenario5.xml",
                vector_element_in_non_vector(NHH, "<nonHumanHostsModifications>", "</nonHumanHostsModifications>")),
        Variant("add_nhh_non_vector", "scenario5.xml",
                vector_element_in_non_vector(NHH, "<addNonHumanHosts>", "</addNonHumanHosts>")),
        Variant("nhh_modification_species_missing", NHH, lambda s: drop_element(s, *NHH_FUNESTUS)),
        Variant("nhh_modification_unknown_species", NHH,
                lambda s: rep_first(s, NHH_FUNESTUS[0], NHH_FUNESTUS[0].replace("funestus", "nosuch"))),
        Variant("nhh_modification_effect_above_one", NHH,
                nhh_modification_effect("fecundityReduction", '<preprandialKillingEffect initial="0.0"/>',
                                        '<preprandialKillingEffect initial="1.5"/>')),
        Variant("add_nhh_species_missing", NHH,
                lambda s: drop_element(s, '<anopheles mosquito="funestus">\n                    <mosqRelativeAvailabilityHuman',
                                       "</anopheles>")),
    ],
    "host": [
        *(Variant(f"het_workaround_{o.lower()}", "scenario5.xml", model_option(o))
          for o in ("TRANS_HET", "COMORB_TRANS_HET", "TRANS_TREAT_HET")),
        Variant("lognormal_bad_param_16", "scenarioNoInterv.xml",
                lambda s: rep(s, 'number="16" value="0.05"', 'number="16" value="1.0"')),
        Variant("lognormal_new_infections_checkpoint", "scenarioNoInterv.xml", args=["--checkpoint"], runs=2),
        Variant("neg_bin_param_16_small", "scenario5.xml", model_option("NEGATIVE_BINOMIAL_MASS_ACTION")),
        Variant("neg_bin_checkpoint", "scenario5.xml",
                lambda s: rep(model_option("NEGATIVE_BINOMIAL_MASS_ACTION")(s), 'number="16" value="0.05"',
                              'number="16" value="2"'), ["--checkpoint"], runs=2),
        *(Variant(f"incidence_no_param_{n}", "scenario5.xml", lambda s, n=n: drop_parameter(s, n))
          for n in INCIDENCE_READ_ORDER),
        *(Variant(f"incidence_no_params_{m}_{n}", "scenario5.xml",
                  lambda s, m=m, n=n: drop_parameter(drop_parameter(s, m), n))
          for m, n in zip(INCIDENCE_READ_ORDER, INCIDENCE_READ_ORDER[1:])),
        Variant("demography_altered", "scenario5.xml",
                lambda s: rep(s, '<group poppercent="3.474714994" upperbound="1"/>',
                              '<group poppercent="6" upperbound="1"/>')),
        Variant("demography_one_group", "scenario5.xml",
                lambda s: re.sub(r'(<ageGroup [^>]*>).*?(</ageGroup>)',
                                 r'\1<group poppercent="100" upperbound="90"/>\2', s, count=1, flags=re.S)),
        Variant("demography_max_age_fraction", "scenario5.xml",
                lambda s: rep(s, 'maximumAgeYrs="90"', 'maximumAgeYrs="50.5"')),
        Variant("demography_pop_size_odd", "scenario5.xml", lambda s: rep(s, 'popSize="100"', 'popSize="137"')),
        Variant("demography_pop_size_zero", "scenario5.xml", lambda s: rep(s, 'popSize="100"', 'popSize="0"')),
    ],
    "interventions": [
        Variant("print_monitoring_all", MA, args=["--print-interventions"]),
        Variant("print_2itns", ITNS, args=["--print-interventions"]),
        Variant("print_non_human_hosts", "scenarioNonHumanHosts.xml", args=["--print-interventions"]),
        Variant("print_trap", "scenarioTrapTest.xml", args=["--print-interventions"]),
        Variant("verbose_monitoring_all", MA, args=["--verbose"]),
        Variant("monitoring_all_checkpoint", MA, args=["--checkpoint"], runs=2),
        Variant("2itns_checkpoint", ITNS, args=["--checkpoint"], runs=2),
        Variant("change_eir_checkpoint", "scenario12.xml", args=["--checkpoint"], runs=2),
        Variant("change_eir_exact_days", "scenario12.xml", keep_change_eir_days(NON_VECTOR_CHANGE_EIR_REQUIRED_DAYS)),
        Variant("vaccine_report_tbv_not_deployed", MA, tbv_not_deployed),
        Variant("vaccine_report_pev_first_tbv_not_deployed", MA, lambda s: pev_first(tbv_not_deployed(s))),
        Variant("vaccine_report_bsv_first", MA, vaccine_first("BSV")),
        Variant("clear_immunity", MA, with_clear_immunity),
        Variant("screen_stochastic_partial_coverage", "scenario12a.xml", partial_stochastic_screen),
        Variant("triggered_by_treatment", "scenario5.xml", triggered_by_treatment("PEV")),
        *(Variant(f"triggered_{name}_by_treatment", "scenarioIRS30.xml", triggered_by_treatment(component))
          for name, component in (("itn", "ITN"), ("irs", "IRS"), ("gvi", "vectorDeterrent"))),
        Variant("triggered_effective_gvi_by_treatment", "scenarioIRS30.xml",
                lambda s: triggered_by_treatment("vectorDeterrent")(effective_gvi(s))),
        Variant("triggered_vectors_by_treatment", "scenarioIRS30.xml",
                lambda s: triggered_by_treatment("ITN", "IRS", "vectorDeterrent")(effective_gvi(s))),
        Variant("triggered_age_limited_by_treatment", "scenario5.xml",
                lambda s: triggered_by_treatment("PEV", limits=' minAge="1" maxAge="5"')(
                    rep(s, 'popSize="100"', 'popSize="1000"'))),
        Variant("continuous_begin_end", MA,
                continuous_windows('<deploy coverage="0.35" targetAgeYrs="0.0833"/>',
                                   [(f"{b}t", f"{b + 50}t") for b in range(100, 1800, 150)])),
        *(Variant(f"sub_pop_removal_{o}", "scenarioSubPopRemoval.xml", only_removal(o))
          for o in ("onFirstBout", "onFirstTreatment", "onFirstInfection")),
        Variant("restrict_to_sub_pop", ITNS, lambda s: rep(s, 'complement="true"', 'complement="false"')),
        Variant("continuous_availability_filter", MA,
                lambda s: rep(s, 'targetAgeYrs="0.01"', 'targetAgeYrs="0.01" minAvailability="20" maxAvailability="80"')),
        Variant("dt_cohort_self", MA, mda_tree_cohort("MDA")),
        Variant("timed_after_last_survey", MA,
                lambda s: rep(s, '<deploy coverage="0.20" time="1168t"/>', '<deploy coverage="0.20" time="5000t"/>')),
        Variant("duplicate_component_id", MA,
                lambda s: rep(s, '<component id="GVI" name="Monitoring GVI">', '<component id="ITN" name="Monitoring GVI">')),
        Variant("unknown_deployment_component", MA,
                lambda s: rep(s, '<component id="monitoringCohort"/>', '<component id="nosuch"/>')),
        Variant("cohort_unknown_component", MA,
                lambda s: rep(s, '<subPop id="monitoringCohort" number="1"/>', '<subPop id="nosuch" number="1"/>')),
        Variant("repeat_step_without_end", MA, lambda s: rep(s, 'repeatStep="292t" repeatEnd="731t"', 'repeatStep="292t"')),
        Variant("repeat_step_zero", MA, lambda s: rep(s, 'repeatStep="292t"', 'repeatStep="0t"')),
        Variant("duplicate_deploy_date", MA,
                lambda s: rep(s, '<deploy coverage="0.20" time="1168t"/>', '<deploy coverage="0.20" time="438t"/>')),
        Variant("timed_before_start", MA,
                lambda s: rep(s, '<deploy coverage="0.20" time="1168t"/>', '<deploy coverage="0.20" time="-5t"/>')),
        Variant("cumulative_unknown_component", ITNS,
                lambda s: rep(s, '<cumulativeCoverage component="IRS"/>', '<cumulativeCoverage component="nosuch"/>')),
        Variant("continuous_target_age_zero", MA, lambda s: rep(s, 'targetAgeYrs="0.01"', 'targetAgeYrs="0"')),
        Variant("continuous_target_age_too_old", MA, lambda s: rep(s, 'targetAgeYrs="0.01"', 'targetAgeYrs="200"')),
        Variant("vaccine_no_initial_efficacy", "scenario5.xml", without_tbv_efficacy),
        Variant("vaccine_phenotype_unknown_allele", "scenarioPEV.xml",
                lambda s: rep_first(s, PEV_R, PEV_R.replace('"resistant"', '"nope"'))),
        Variant("vaccine_phenotype_duplicate", "scenarioPEV.xml", lambda s: rep_first(s, PEV_R, PEV_S)),
        Variant("vaccine_phenotype_missing", "scenarioPEV.xml", lambda s: rep_first(s, PEV_R, "")),
        Variant("vaccine_phenotype_code_beyond_genotypes", "scenarioPEV.xml",
                lambda s: rep_first(rep(s, "</parasiteGenetics>", SOLO_LOCUS), PEV_R,
                                    PEV_R + '<restriction onLocus="solo" toAllele="only"/>')),
        Variant("vaccine_no_genotype_option_checkpoint", "scenarioPEV.xml", pev_without_genotype_option,
                ["--checkpoint"], runs=2),
        Variant("vaccine_phenotype_no_restrictions", "scenarioPEV.xml",
                lambda s: rep_first(rep_first(s, PEV_S, ""), PEV_R, "")),
        Variant("vaccine_phenotype_single_unrestricted", "scenarioPEV.xml",
                with_pev_phenotypes(vaccine_phenotype("all", [], 0.8))),
        Variant("vaccine_genotype_locus_order", "scenarioPEV.xml", lambda s: rep(s, '<locus name="x">', SOLO_FIRST)),
        Variant("vaccine_genotype_two_loci", "scenarioPEV.xml",
                two_loci_pev(vaccine_phenotype("sensitive", [("x", "sensitive")], 1.0),
                             vaccine_phenotype("resistant", [("x", "resistant")], 0.0))),
        Variant("vaccine_genotype_two_loci_split", "scenarioPEV.xml", two_loci_pev(*PEV_TWO_LOCI_SPLIT)),
        Variant("vaccine_genotype_per_locus_phenotypes", "scenarioPEV.xml",
                lambda s: with_pev_phenotypes(vaccine_phenotype("s", [("x", "sensitive")], 1.0),
                                              vaccine_phenotype("r", [("x", "resistant")], 0.0),
                                              vaccine_phenotype("a", [("y", "a")], 0.3),
                                              vaccine_phenotype("b", [("y", "b")], 0.7))(
                    rep_first(s, "</locus>", LOCUS_Y))),
        Variant("vaccine_genotype_two_loci_hrp2_effect", "scenarioPEV.xml",
                two_loci_pev(*PEV_TWO_LOCI_SPLIT[:1],
                             vaccine_phenotype("s_lost", [("x", "sensitive")] + HRP2_LOST, 0.5),
                             *PEV_TWO_LOCI_SPLIT[2:])),
        Variant("vector_component_non_vector", "scenario5.xml", gvi_in_non_vector),
        Variant("triggered_unknown_component", "scenario5.xml", triggered_by_treatment("nosuch")),
        Variant("triggered_age_order", "scenario5.xml", triggered_by_treatment("PEV", limits=' minAge="5" maxAge="1"')),
        Variant("triggered_coverage", "scenario5.xml",
                lambda s: rep(triggered_by_treatment("PEV")(s), '<deploy p="0.5">', '<deploy p="1.5">')),
        Variant("dt_cohort_later_component", MA, mda_tree_cohort("PEV")),
        Variant("dt_deploy_self", MA, mda_tree_negative('<deploy component="MDA"/>')),
        Variant("dt_deploy_later_component", MA, mda_tree_negative('<deploy component="PEV"/>')),
        Variant("dt_deploy_expiring_cohort", MA, dt_deploy_expiring_cohort),
        Variant("itn_logit_no_hole_index_max", "scenarioLifeNet2.xml",
                lambda s: rep(s, '<holeIndexMax value="145200"/>', "")),
        Variant("itn_hole_index_max_tiny", "scenarioLifeNet2.xml",
                lambda s: rep(s, '<holeIndexMax value="145200"/>', '<holeIndexMax value="1e-300"/>')),
        Variant("itn_hole_index_max_zero", "scenarioLifeNet2.xml",
                lambda s: rep(s, '<holeIndexMax value="145200"/>', '<holeIndexMax value="0"/>')),
        Variant("itn_fecundity_reduction", "scenarioLifeNet1.xml",
                lambda s: rep(s, LIFENET1_POST, LIFENET1_POST + '<fecundityReduction baseFactor="0.05" holeFactor="0" '
                              'holeScalingFactor="0.1" insecticideFactor="0.5" insecticideScalingFactor="0.1" '
                              'interactionFactor="0"/>')),
        Variant("itn_fecundity_reduction_logit", "scenarioLifeNet2.xml",
                lambda s: rep(s, LIFENET_POST_LOGIT, LIFENET_POST_LOGIT + '<fecundityReductionLogit baseFactor="-2.0" '
                              'holeFactor="-0.01" insecticideFactor="2.5" interactionFactor="0.005"/>')),
        Variant("itn_prop_active_zero", "scenarioLifeNet1.xml",
                lambda s: rep(s, 'propActive="1.0"', 'propActive="0"')),
        Variant("irs_simple_mpd", "scenarioLifeNet1.xml", irs_in_lifenet()),
        Variant("irs_fecundity_reduction", "scenarioLifeNet1.xml",
                irs_in_lifenet('<fecundityReduction baseFactor="0.01" insecticideFactor="0.3" '
                               'insecticideScalingFactor="0.006"/>')),
        Variant("irs_usage", "scenario2ITNs.xml",
                lambda s: rep(s, '<initialInsecticide mean="118"/>', '<usage value="0.5"/><initialInsecticide mean="118"/>')),
        Variant("irs_prop_active_zero", "scenario2ITNs.xml",
                within("<IRS>", GAMBIAE_PARAMS, '<anophelesParams mosquito="gambiae_ss" propActive="0">')),
        Variant("gvi_usage", "scenarioAvailabilityFilter.xml",
                within("<GVI>", "<decay ", '<usage value="0.5"/><decay ')),
        Variant("gvi_prop_active_zero", "scenarioAvailabilityFilter.xml",
                within("<GVI>", GAMBIAE_PARAMS, '<anophelesParams mosquito="gambiae_ss" propActive="0">')),
        Variant("itn_usage_out_of_range", "scenario2ITNs.xml",
                lambda s: rep_first(s, '<usage value="0.8"/>', '<usage value="1.5"/>')),
        Variant("irs_usage_out_of_range", "scenario2ITNs.xml",
                lambda s: rep(s, '<initialInsecticide mean="118"/>', '<usage value="1.5"/><initialInsecticide mean="118"/>')),
        Variant("itn_prop_active_half", "scenarioLifeNet1.xml", lambda s: rep(s, 'propActive="1.0"', 'propActive="0.5"')),
        Variant("irs_prop_active_half", "scenario2ITNs.xml",
                within("<IRS>", GAMBIAE_PARAMS, '<anophelesParams mosquito="gambiae_ss" propActive="0.5">')),
        Variant("irs_fecundity_base_factor", "scenarioLifeNet1.xml",
                irs_in_lifenet('<fecundityReduction baseFactor="1.5" insecticideFactor="0.3" '
                               'insecticideScalingFactor="0.006"/>')),
        Variant("timed_min_age_above_max", "scenario2ITNs.xml",
                lambda s: rep(s, '<deploy coverage="0.018696" maxAge="5" minAge="1" time="0"/>',
                              '<deploy coverage="0.018696" maxAge="1" minAge="5" time="0"/>')),
        Variant("copula_corr_without_var", "scenarioGaussianCopulaGammaDeployed.xml",
                lambda s: rep(s, 'coverageCorr="1.0" coverageVar="0.15"', 'coverageCorr="1.0"')),
        Variant("copula_negative_variance", "scenarioGaussianCopulaGammaDeployed.xml",
                lambda s: rep(s, 'coverageCorr="1.0" coverageVar="0.15"', 'coverageCorr="1.0" coverageVar="-0.15"')),
        Variant("itn_killing_bounds_message", "scenario2ITNs.xml",
                lambda s: rep_first(s, '<preprandialKillingEffect baseFactor="0.09" holeFactor="0.57" holeScalingFactor="0.1" '
                                    'insecticideFactor="0.604" insecticideScalingFactor="1" interactionFactor="-0.424"/>',
                                    '<preprandialKillingEffect baseFactor="0.9" holeFactor="0" holeScalingFactor="0.1" '
                                    'insecticideFactor="0.2" insecticideScalingFactor="1" interactionFactor="0"/>')),
        Variant("itn_attacking_bounds_message", "scenarioLifeNet1.xml",
                lambda s: rep(rep(s, 'baseFactor="0.9847168" holeFactor="-0.6102794" holeScalingFactor="0.01165491" '
                                  'insecticideFactor="-0.01033009"',
                                  'baseFactor="0.1" holeFactor="0.9" holeScalingFactor="0.01165491" insecticideFactor="-0.5"'),
                              'interactionFactor="0.6358927"', 'interactionFactor="0"')),
        Variant("vivax_bsv", "scenarioVivax.xml", vivax_with_component(BSV_ELT)),
        Variant("vivax_treat_simple", "scenarioVivax.xml",
                vivax_with_component('<treatSimple durationLiver="0" durationBlood="-1t"/>')),
        Variant("vivax_treat_simple_liver", "scenarioVivax.xml",
                vivax_with_component('<treatSimple durationLiver="-1t" durationBlood="-1t"/>')),
        Variant("clear_liver_timed_common", "scenarioPenny.xml",
                with_repeated_component('<interventions name="none"/>', CLEAR_LIVER)),
        Variant("clear_liver_timed_descriptive", "scenarioNoInterv.xml",
                with_repeated_component('<interventions name="No interventions"/>', CLEAR_LIVER)),
        Variant("imported_infections_period", MA,
                lambda s: rep(s, '<timed>\n        <rate time="0t" value="5"/>',
                              '<timed period="1y">\n        <rate time="0t" value="5"/><rate time="0.5y" value="0"/>')),
        Variant("nhh_resting_killing_effect", "scenarioNonHumanHosts.xml",
                nhh_modification_effect("fecundityReduction", '<restingKillingEffect initial="0.0"/>',
                                        '<restingKillingEffect initial="0.5"/>')),
    ],
    "monitoring": [
        Variant("cts_during_init_checkpoint", "scenarioSimpleMPDTest.xml", args=["--checkpoint"], runs=2),
        Variant("cts_during_init_true", MA, lambda s: rep(s, CTS_MA, '<continuous duringInit="true" period="30t">')),
        Variant("cts_unknown_option", MA, lambda s: rep(s, CTS_MA, CTS_MA + '<option name="nosuch" value="true"/>')),
        Variant("cts_vector_option_non_vector", "scenario1.xml",
                lambda s: rep(s, '<continuous period="5d">', '<continuous period="5d"><option name="N_v0" value="true"/>')),
        Variant("cts_period_zero", MA, lambda s: rep(s, CTS_MA, '<continuous duringInit="false" period="0t">')),
        Variant("cts_ctsout_name", MA, args=["--ctsout", "ctsout-other.txt"]),
        Variant("print_survey_times", MA, args=["--print-survey-times"]),
        Variant("survey_repeat_unreported_last", MA, survey_repeat_unreported_last, ["--print-survey-times"]),
        Variant("survey_repeat_without_end", MA,
                lambda s: rep(s, "<surveyTime>365t</surveyTime>", '<surveyTime repeatStep="73t">365t</surveyTime>')),
        Variant("survey_repeat_step_zero", MA,
                lambda s: rep(s, "<surveyTime>365t</surveyTime>",
                              '<surveyTime repeatStep="0t" repeatEnd="1000t">365t</surveyTime>')),
        Variant("survey_bad_date", MA, lambda s: rep(s, "<surveyTime>365t</surveyTime>", "<surveyTime>abc</surveyTime>")),
        Variant("survey_unknown_option", MA, lambda s: rep(s, NHOST, NHOST + '<option name="nosuch" value="true"/>')),
        Variant("survey_obsolete_option", MA, lambda s: rep(s, NHOST, NHOST + '<option name="contrib" value="true"/>')),
        Variant("survey_nnmftreatments_option", MA,
                lambda s: rep(s, NHOST, NHOST + '<option name="nNMFTreatments" value="true" outputNumber="99"/>')),
        Variant("survey_duplicate_output_number", MA,
                lambda s: rep(s, NHOST, '<option name="nHost" value="true" outputNumber="1"/>')),
        Variant("survey_by_species_unsupported", MA,
                lambda s: rep(s, NHOST, '<option name="nHost" value="true" bySpecies="true"/>')),
        Variant("output_binary", MA, args=["--output-format", "bin"]),
        Variant("output_compressed", MA, args=["--compress-output"]),
        Variant("cohorts_two_checkpoint", MA, lambda s: rep(s, COHORT_MA, COHORT_MA + '<subPop id="ITN" number="2"/>'),
                ["--checkpoint"], runs=2),
        Variant("cohort_sub_pop_twice", MA,
                lambda s: rep(s, COHORT_MA, COHORT_MA + '<subPop id="monitoringCohort" number="2"/>')),
        Variant("cohort_number_not_power_of_2", MA,
                lambda s: rep(s, COHORT_MA, '<subPop id="monitoringCohort" number="3"/>')),
        Variant("cohort_number_too_large", MA,
                lambda s: rep(s, COHORT_MA, '<subPop id="monitoringCohort" number="4194304"/>')),
        Variant("cohort_number_above_32_bits", MA,
                lambda s: rep(s, COHORT_MA, '<subPop id="monitoringCohort" number="4294967297"/>')),
        Variant("start_date", MA, lambda s: rep(s, MON_MA, MON_MA[:-1] + ' startDate="1990-07-01">'),
                ["--print-survey-times"]),
        Variant("start_date_bad_format", MA, lambda s: rep(s, MON_MA, MON_MA[:-1] + ' startDate="abc">')),
        Variant("start_date_bad_month", MA, lambda s: rep(s, MON_MA, MON_MA[:-1] + ' startDate="1990-13-01">')),
        Variant("age_group_lowerbound_positive", MA,
                lambda s: rep(s, AGE_GROUP_MA, AGE_GROUP_MA.replace('lowerbound="0"', 'lowerbound="1"'))),
        Variant("survey_time_whitespace", MA,
                lambda s: rep(s, "<surveyTime>365t</surveyTime>", "<surveyTime>\n  365t </surveyTime>")),
        Variant("survey_negative_output_number", MA,
                lambda s: rep(s, NHOST, '<option name="nHost" value="true" outputNumber="-1"/>')),
        Variant("survey_by_age_false", MA, lambda s: rep(s, NHOST, '<option name="nHost" value="true" byAge="false"/>')),
        Variant("survey_by_cohort_false", MA,
                lambda s: rep(s, NHOST, '<option name="nHost" value="true" byCohort="false"/>')),
        Variant("survey_by_species_false", MA,
                lambda s: rep(s, '<option name="Vector_Nv0" value="true" bySpecies="true"/>',
                              '<option name="Vector_Nv0" value="true" bySpecies="false"/>')),
        Variant("survey_by_genotype_false", MA,
                lambda s: rep(s, '<option name="nInfectByGenotype" value="true" byGenotype="true"/>',
                              '<option name="nInfectByGenotype" value="true" byGenotype="false"/>')),
        Variant("survey_by_drug_type_false", MA,
                lambda s: rep(s, '<option name="nHostDrugConcNonZero" value="true" byDrugType="true"/>',
                              '<option name="nHostDrugConcNonZero" value="true" byDrugType="false"/>')),
        Variant("cts_during_init_default", MA, lambda s: rep(s, CTS_MA, '<continuous period="30t">')),
        Variant("conditions_checkpoint", TMSAT, args=["--checkpoint"], runs=2),
        Variant("condition_unreported_measure", TMSAT,
                lambda s: rep(s, '<option name="nTreatments1" value="true"/>',
                              '<option name="nTreatments1" value="false"/>')),
        Variant("condition_unknown_measure", TMSAT, lambda s: rep(s, 'measure="nTreatments1"', 'measure="nosuch"')),
        Variant("condition_invalid_measure", TMSAT, lambda s: rep(s, 'measure="nTreatments1"', 'measure="nUncomp"')),
        Variant("condition_max_value", TMSAT, lambda s: rep(s, 'minValue="80"', 'maxValue="80"')),
        Variant("condition_initial_state_false", TMSAT,
                lambda s: rep(condition_deploy_before_first_survey(s), 'initialState="true"', 'initialState="false"')),
        Variant("condition_patent_reported", TMSAT, condition_on_patent_infections),
        Variant("condition_patent_unreported", TMSAT,
                lambda s: rep(condition_on_patent_infections(s), '<option name="totalPatentInf" value="true"/>',
                              '<option name="totalPatentInf" value="false"/>')),
    ],
    "falciparum-init": [
        Variant("molineaux_no_weight", "scenarioMolineaux.xml", lambda s: drop_element(s, "<weight ", "</weight>")),
        Variant("molineaux_no_param_34", "scenarioMolineaux.xml", lambda s: drop_parameter(s, 34)),
        Variant("descriptive_latentp_bad", "scenario5.xml", lambda s: rep(s, 'latentp="3t"', 'latentp="abc"')),
        Variant("descriptive_1_day", "scenario5.xml", lambda s: rep(s, 'interval="5"', 'interval="1"')),
        Variant("descriptive_no_densities", "scenario5.xml", omit_resource="densities.csv"),
        Variant("empirical_no_autoregression", "scenarioEmpirical.xml", omit_resource="autoRegressionParameters.csv"),
        Variant("dummy", "scenarioPenny.xml", lambda s: rep(s, "PENNY_WITHIN_HOST_MODEL", "DUMMY_WITHIN_HOST_MODEL")),
        Variant("dummy_checkpoint", "scenarioPenny.xml",
                lambda s: rep(s, "PENNY_WITHIN_HOST_MODEL", "DUMMY_WITHIN_HOST_MODEL"), ["--checkpoint"], runs=2),
        Variant("molineaux_latentp_bad_no_param_34", "scenarioMolineaux.xml",
                lambda s: rep(drop_parameter(s, 34), 'latentp="15d"', 'latentp="abc"')),
        Variant("descriptive_latentp_bad_no_param_2", "scenario5.xml",
                lambda s: rep(drop_parameter(s, 2), 'latentp="3t"', 'latentp="abc"')),
        Variant("vivax_latentp_bad", "scenarioVivax.xml", lambda s: rep(s, 'latentp="10d"', 'latentp="abc"')),
    ] + [
        Variant(f"descriptive_no_param_{n}", "scenario5.xml", lambda s, n=n: drop_parameter(s, n))
        for n in (2, 6, 22, 23, 27)
    ] + [
        Variant("descriptive_no_params_23_27", "scenario5.xml", lambda s: drop_parameter(drop_parameter(s, 23), 27)),
    ],
    "model_setup": [
        Variant("name_unknown", "scenarioModelNameNoOverrides.xml",
                lambda s: rep(s, '<ModelName name="base"/>', '<ModelName name="nope"/>')),
        Variant("name_unknown_bad_start_date", "scenarioModelNameNoOverrides.xml",
                lambda s: rep(rep(s, '<ModelName name="base"/>', '<ModelName name="nope"/>'),
                              'startDate="1970-01-01"', 'startDate="abc"')),
        Variant("name_base_with_overrides", "scenario5.xml",
                lambda s: rep(s, "<ModelOptions>", '<ModelName name="base"/>\n    <ModelOptions>')),
        Variant("option_unknown", "scenario5.xml", model_option("NOPE")),
        Variant("option_schema_31", "scenario5.xml", model_option("PENALISATION_EPISODES")),
        Variant("option_ipti", "scenario5.xml", model_option("IPTI_SP_MODEL")),
        Variant("option_only_at_risk", "scenario5.xml", model_option("REPORT_ONLY_AT_RISK")),
        Variant("option_ignored", "scenario5.xml", model_option("INCLUDES_PK_PD")),
        Variant("option_ignored_nodeprec", "scenario5.xml", model_option("INCLUDES_PK_PD"),
                ["--no-deprecation-warnings"]),
        Variant("option_later_wins", "scenario5.xml", model_option("MAX_DENS_CORRECTION")),
        Variant("option_requires", "scenario5.xml",
                lambda s: rep(s, '<option name="INNATE_MAX_DENS" value="false"/>',
                              '<option name="INNATE_MAX_DENS" value="true"/>')),
        Variant("option_incompatible", "scenario5.xml",
                lambda s: model_option("COMORB_TRANS_HET")(model_option("TRANS_HET")(s))),
        Variant("option_print", "scenario5.xml", model_option("TRANS_HET"), ["--print-model"]),
        Variant("parameter_duplicate", "scenario5.xml",
                lambda s: rep(s, '<parameters interval="5" latentp="3t">',
                              '<parameters interval="5" latentp="3t">\n      <parameter number="15" value="0.2"/>')),
        Variant("parameter_unknown", "scenario5.xml",
                lambda s: rep(s, '<parameters interval="5" latentp="3t">',
                              '<parameters interval="5" latentp="3t">\n      <parameter number="99" value="0.2"/>')),
        Variant("parameter_missing", "scenario5.xml",
                lambda s: rep(s, 'number="1" value="0.050736"', 'number="40" value="0.050736"')),
        Variant("interval_3", "scenario5.xml", lambda s: rep(s, 'interval="5"', 'interval="3"')),
    ],
    "loading": [
        Variant("new_schema_version", "scenario5.xml", lambda s: rep(s, 'schemaVersion="50"', 'schemaVersion="51"')),
        Variant("no_name_no_model_options", "scenario5.xml",
                lambda s: drop_element(s, "<ModelOptions>", "</ModelOptions>")),
        Variant("schema_invalid", "scenario5.xml",
                lambda s: rep(s, '<clinical healthSystemMemory="6"/>', '<clinical healthSystemMemory="6"/><nope/>')),
    ],
    "units": [
        Variant("sample_interpolations", "scenario5.xml", args=["--sample-interpolations"]),
        Variant("sample_interpolations_change_hs", "scenario4.xml", args=["--sample-interpolations"]),
        Variant("sample_interpolations_weight", "scenarioMolineaux.xml", args=["--sample-interpolations"]),
        Variant("sample_interpolations_vivax_change_hs", "scenarioVivaxChangeHS.xml",
                args=["--sample-interpolations"]),
        Variant("sample_interpolations_nmf", "scenarioVecFullTest.xml", args=["--sample-interpolations"]),
        Variant("change_hs_nodeprec", "scenario4.xml", args=["--no-deprecation-warnings"]),
        Variant("change_hs_late_date", "scenario4.xml",
                lambda s: rep(s, '<timedDeployment time="0">', '<timedDeployment time="2600-01-01">')),
        Variant("decay_steps", ITNS, lambda s: rep(s, '<decay L="4" function="exponential"/>',
                                                   '<decay L="292t" function="exponential"/>')),
        Variant("decay_nodeprec", ITNS, args=["--no-deprecation-warnings"]),
        Variant("decay_checkpoint", ITNS, args=["--checkpoint"], runs=2),
        Variant("change_hs_checkpoint", "scenario4.xml", args=["--checkpoint"], runs=2),
        Variant("memory_days", "scenario5.xml", lambda s: rep(s, 'healthSystemMemory="6"', 'healthSystemMemory="30d"')),
        Variant("memory_fractional", "scenario5.xml",
                lambda s: rep(s, 'healthSystemMemory="6"', 'healthSystemMemory="1.5d"')),
        Variant("memory_unknown_unit", "scenario5.xml",
                lambda s: rep(s, 'healthSystemMemory="6"', 'healthSystemMemory="6s"')),
        Variant("memory_overflow", "scenario5.xml",
                lambda s: rep(s, 'healthSystemMemory="6"', 'healthSystemMemory="99999999999t"')),
        Variant("latentp_no_unit", "scenario5.xml", lambda s: rep(s, 'latentp="3t"', 'latentp="3"')),
        Variant("latentp_years", "scenario5.xml", lambda s: rep(s, 'latentp="3t"', 'latentp="1y"')),
        Variant("survey_repeat_fractional", "scenario5.xml",
                lambda s: rep(s, SURVEY_1T, SURVEY_1T.replace('repeatStep="1y"', 'repeatStep="1.5d"'))),
        Variant("survey_repeat_unknown_unit", "scenario5.xml",
                lambda s: rep(s, SURVEY_1T, SURVEY_1T.replace('repeatStep="1y"', 'repeatStep="1w"'))),
        Variant("survey_feb_29", "scenario5.xml", lambda s: rep(s, SURVEY_1T, SURVEY_1T.replace(">1t<", ">2000-02-29<"))),
        Variant("start_date_survey_dates", "scenario5.xml",
                lambda s: rep(rep(s, MONITORING_5, MONITORING_5[:-1] + ' startDate="2000-01-01">'), SURVEY_1T,
                              SURVEY_1T.replace(">1t<", ">2000-01-06<").replace("20.027y", "2020-01-10"))),
        Variant("start_date_survey_before", "scenario5.xml",
                lambda s: rep(rep(s, MONITORING_5, MONITORING_5[:-1] + ' startDate="2000-01-01">'), SURVEY_1T,
                              SURVEY_1T.replace(">1t<", ">1999-12-01<"))),
        *(Variant(f"decay_{name}", IRS30, lambda s, d=decay: rep(s, IRS_DECAY, d)) for name, decay in DECAY_VARIANTS),
    ],
    "logging": [
        Variant("genotypes_print_eir", G, args=["--print-genotypes", "--print-EIR"]),
        Variant("old_schema_version", "scenario5.xml", lambda s: rep(s, 'schemaVersion="50"', 'schemaVersion="49"')),
        Variant("change_eir_too_few_days", "scenario12.xml",
                keep_change_eir_days(NON_VECTOR_CHANGE_EIR_REQUIRED_DAYS - 1)),
        Variant("uninfect_vectors_forced", "scenario12.xml",
                lambda s: rep(s, "    </human>\n  </interventions>", "    </human>\n    <uninfectVectors name=\"u\">"
                              '<timedDeployment time="7t"/></uninfectVectors>\n  </interventions>')),
        Variant("itn_killing_logit_negative", "scenarioITNHoleIndexMaxZero.xml",
                lambda s: rep(s, 'holeFactor="-0.34248" insecticideFactor="3.44955"',
                              'holeFactor="-0.34248" insecticideFactor="-1"')),
        Variant("itn_entering_logit_positive", "scenarioITNHoleIndexMaxZero.xml",
                lambda s: rep(s, 'insecticideFactor="-2.8851"', 'insecticideFactor="2.8851"')),
        Variant("itn_deterrency_above_one", ITNS,
                lambda s: rep_first(s, '<deterrency holeFactor="0.5" holeScalingFactor="0.1" insecticideFactor="0.67"',
                                    '<deterrency holeFactor="1.5" holeScalingFactor="0.1" insecticideFactor="1.2"')),
        Variant("itn_deterrency_interaction_zero", ITNS,
                lambda s: rep_first(s, 'insecticideScalingFactor="0.1" interactionFactor="1.492537"',
                                    'insecticideScalingFactor="0.1" interactionFactor="0"')),
        Variant("irs_entering_above_one", "scenarioLifeNet1.xml",
                lambda s: rep(s, 'insecticideFactor="0.1553273"', 'insecticideFactor="1.5"')),
    ],
    "cli": [
        Variant(f"{label}_{flags}", scenario, args=args, runs=2)
        for label, scenario in (("5", "scenario5.xml"), ("vec", "scenarioVecTest.xml"))
        for flags, args in (("default", []), ("verbose_progress", ["--verbose", "--progress"]),
                            ("checkpoint", ["--checkpoint", "--verbose", "--progress"]),
                            ("checkpoint_stop", ["--checkpoint-stop", "--verbose", "--progress"]))
    ] + [
        Variant("short_verbose", "scenario5.xml", args=["-V"]),
        Variant("checkpoint_file", "scenario5.xml", args=["--checkpoint-file", "checkpoint_named"], runs=2),
        Variant("short_checkpoint", "scenario5.xml", args=["-c"], runs=2),
        Variant("print_model", "scenario5.xml", args=["--print-model"]),
        Variant("short_print_model", "scenario5.xml", args=["-m"]),
        Variant("print_eir", "scenarioVecTest.xml", args=["--print-EIR"]),
        Variant("print_interventions", "scenario5.xml", args=["--print-interventions"]),
        Variant("print_survey_times", "scenario5.xml", args=["--print-survey-times"]),
        Variant("print_genotypes", "scenarioGenotypes.xml", args=["--print-genotypes"]),
        Variant("validate_only", "scenario5.xml", args=["--validate-only"]),
        Variant("no_deprecation_warnings", "scenario5.xml", args=["--no-deprecation-warnings"]),
        Variant("output_format_bin", "scenario5.xml", args=["--output-format", "bin"]),
        Variant("compress_output", "scenario5.xml", args=["-z"]),
        Variant("output_name", "scenario5.xml", args=["--output", "output_named", "--ctsout", "ctsout_named.txt"]),
        Variant("name", "scenario5.xml", args=["--name", "5"], pass_scenario=False),
        Variant("bad_long_flag", "scenario5.xml", args=["--no-such-option"]),
        Variant("bad_short_flag", "scenario5.xml", args=["-Q"]),
        Variant("unexpected_parameter", "scenario5.xml", args=["stray"]),
        Variant("missing_argument", "scenario5.xml", args=["--output"]),
        Variant("help", "scenario5.xml", args=["--help"]),
        Variant("version", "scenario5.xml", args=["--version"]),
        Variant("missing_scenario", "scenario5.xml", args=["--scenario", "/nonexistent/scenario.xml"],
                pass_scenario=False),
        Variant("truncated_checkpoint", "scenario5.xml", args=["--checkpoint"], runs=2,
                before_run=truncate_checkpoint_before_resume),
        Variant("extended_checkpoint", "scenario5.xml", args=["--checkpoint"], runs=2,
                before_run=extend_checkpoint_before_resume),
        Variant("schema_error", "scenario5.xml", lambda s: rep(s, "<monitoring", '<monitoring bogus="1"')),
        Variant("schema_missing", "scenario5.xml", lambda s: rep(s, " scenario_current.xsd", " scenario_missing.xsd")),
    ],
}

DEFAULT_GROUPS = sorted(g for g in GROUPS if g != "cli")


TRACE = re.compile(r"(?<=Call stack, starting from )\S+:\d+(?=:)")


def schema_name(text):
    m = re.search(r'schemaLocation="\S+ (\S+)"', text)
    return m.group(1)


def resource_dir(work, omit):
    if omit is None:
        return TEST
    d = os.path.join(work, "resources")
    os.makedirs(d)
    for f in os.listdir(TEST):
        if f != omit and os.path.isfile(os.path.join(TEST, f)):
            os.symlink(os.path.join(TEST, f), os.path.join(d, f))
    return d


def normalise(stream, work, binary):
    return stream.decode("utf-8", "surrogateescape").replace(binary, "OPENMALARIA").replace(work, "WORK")


RUN_TIMEOUT = 600
TIMED_OUT = "timeout"


def timed_out(result):
    return any(code == TIMED_OUT for code, _, _ in result[0])


OM_ERROR_CODES = range(64, 114)


def exit_class(code):
    if code == 0:
        return "success"
    if code in OM_ERROR_CODES:
        return "openmalaria error"
    if code < 0:
        return "signal"
    return "other failure"


def rejected(result):
    return any(code != 0 for code, _, _ in result[0])


def same_rejection(base, cand):
    base_classes = [exit_class(code) for code, _, _ in base[0]]
    return rejected(base) and base_classes == [exit_class(code) for code, _, _ in cand[0]]


def run(binary, variant, text, work):
    os.makedirs(work)
    scenario = os.path.join(work, "scenario.xml")
    with open(scenario, "w") as f:
        f.write(text)
    xsd = schema_name(text)
    built = os.path.join(os.path.dirname(binary), "schema", xsd)
    os.symlink(built if os.path.isfile(built) else os.path.join(SCHEMA, xsd), os.path.join(work, xsd))
    resources = resource_dir(work, variant.omit_resource)
    results = []
    args = ["--resource-path", resources] + (["--scenario", scenario] if variant.pass_scenario else [])
    for index in range(variant.runs):
        if variant.before_run:
            variant.before_run(work, index)
        try:
            p = subprocess.run([binary] + args + variant.args, cwd=work, capture_output=True, timeout=RUN_TIMEOUT)
            code, out, err = p.returncode, p.stdout, p.stderr
        except subprocess.TimeoutExpired as e:
            code, out, err = TIMED_OUT, e.stdout or b"", e.stderr or b""
        stdout, stderr = (normalise(stream, work, binary) for stream in (out, err))
        results.append((code, stdout, TRACE.sub("SOURCE", stderr)))
    files = {}
    for f in sorted(os.listdir(work)):
        if f.startswith(("output", "ctsout", "checkpoint")) or f.endswith(".csv"):
            with open(os.path.join(work, f), "rb") as fh:
                files[f] = fh.read()
    return results, files


def file_digest(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def resources_digest():
    h = hashlib.sha256()
    for f in sorted(os.listdir(TEST)):
        path = os.path.join(TEST, f)
        if os.path.isfile(path):
            h.update(f.encode() + b"\0" + file_digest(path).encode())
    return h.hexdigest()


def function_source(fn):
    if fn is None:
        return ""
    try:
        return inspect.getsource(fn)
    except (OSError, TypeError):
        return repr((fn.__code__.co_code, fn.__code__.co_consts))


class BaseCache:
    def __init__(self, directory, binary):
        self.directory = directory
        self.binary_digest = file_digest(binary)
        self.resources = resources_digest()
        os.makedirs(directory, exist_ok=True)

    def path(self, binary, variant, text):
        xsd = schema_name(text)
        built = os.path.join(os.path.dirname(binary), "schema", xsd)
        schema = built if os.path.isfile(built) else os.path.join(SCHEMA, xsd)
        key = repr((self.binary_digest, self.resources, file_digest(schema) if os.path.isfile(schema) else None,
                    text, variant.args, variant.omit_resource, variant.runs, variant.pass_scenario,
                    function_source(variant.before_run)))
        return os.path.join(self.directory, hashlib.sha256(key.encode()).hexdigest() + ".pickle")

    def run(self, binary, variant, text, work):
        path = self.path(binary, variant, text)
        if os.path.isfile(path):
            with open(path, "rb") as f:
                return pickle.load(f)
        result = run(binary, variant, text, work)
        if not timed_out(result):
            temporary = f"{path}.{os.getpid()}.{id(result)}"
            with open(temporary, "wb") as f:
                pickle.dump(result, f)
            os.replace(temporary, path)
        return result


def compare(opts, cache, root, g, v):
    text = v.transform(read(v.scenario))
    base_binary = os.path.abspath(opts.base)
    work = os.path.join(root, g, v.name)
    base = cache.run(base_binary, v, text, os.path.join(work, "base")) if cache else \
        run(base_binary, v, text, os.path.join(work, "base"))
    cand = run(os.path.abspath(opts.candidate), v, text, os.path.join(work, "candidate"))
    return base, cand


def main():
    parser = argparse.ArgumentParser(
        description="Run crafted scenario variants with a base and a candidate openMalaria and compare their "
                    "stdout, stderr, exit codes, outputs, checkpoint files and CSV files they write (such as "
                    "--sample-interpolations'). The source file and line that a "
                    "traced exception reports in stderr are not compared. A run still going after "
                    f"{RUN_TIMEOUT} s is killed, and its variant counts as differing.")
    parser.add_argument("base", help="base openMalaria binary")
    parser.add_argument("candidate", help="candidate openMalaria binary")
    parser.add_argument("groups", nargs="*", default=DEFAULT_GROUPS,
                        help=f"variant groups (default: {', '.join(DEFAULT_GROUPS)}; the cli group is G-cli, run "
                             f"by util/ab_cli.sh)")
    parser.add_argument("--keep", metavar="DIR", help="run in DIR and keep it, instead of a temporary directory")
    parser.add_argument("-j", "--jobs", type=int, default=int(os.environ.get("OM_JOBS", "4")),
                        help="variants run at once (default: $OM_JOBS or 4)")
    parser.add_argument("--base-cache", metavar="DIR",
                        help="reuse the base binary's results from DIR, keyed by the binary, the test/ resources, "
                             "the schema and the variant's scenario, arguments and before-run hook (default: "
                             "ab-cache next to the base binary)")
    parser.add_argument("--no-cache", action="store_true", help="run the base binary for every variant")
    parser.add_argument("--error-class", action="store_true",
                        help="PLAN.md § Change policy: a variant the base rejects (some run exits non-zero) only "
                             "has to be rejected again, each run's exit code in the same class (success, "
                             f"openMalaria error {OM_ERROR_CODES.start}-{OM_ERROR_CODES.stop - 1}, other failure, "
                             "signal). Its streams and files are not compared. Such a variant that differs "
                             "otherwise is reported as CLASS and does not count as differing.")
    opts = parser.parse_args()
    for g in opts.groups:
        if g not in GROUPS:
            parser.error(f"unknown group {g}")

    root = opts.keep or tempfile.mkdtemp(prefix="ab_scenarios-")
    cache = None if opts.no_cache else BaseCache(
        opts.base_cache or os.path.join(os.path.dirname(os.path.abspath(opts.base)), "ab-cache"),
        os.path.abspath(opts.base))
    differing = 0
    within_class = 0
    variants = [(g, v) for g in opts.groups for v in GROUPS[g]]
    try:
        with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, opts.jobs)) as pool:
            futures = [pool.submit(compare, opts, cache, root, g, v) for g, v in variants]
            for (g, v), future in zip(variants, futures):
                base, cand = future.result()
                hung = timed_out(base) or timed_out(cand)
                same = base == cand and not hung
                same_class = not same and not hung and opts.error_class and same_rejection(base, cand)
                differing += not same and not same_class
                within_class += same_class
                codes = [r[0] for r in base[0]]
                stderr = base[0][-1][2].strip().splitlines()
                errors = [line for line in stderr if "rror" in line]
                shown = (errors or stderr or [""])[0]
                label = "same" if same else "CLASS" if same_class else "DIFF"
                print(f"{label:<5} {g}/{v.name}  exit {codes}  files {sorted(base[1])}  stderr: {shown}")
                if hung:
                    print(f"      timed out after {RUN_TIMEOUT} s: base {timed_out(base)}, candidate {timed_out(cand)}")
                elif not same:
                    print(f"      runs equal: {base[0] == cand[0]}, files equal: {base[1] == cand[1]}, "
                          f"candidate exit {[r[0] for r in cand[0]]}")
    finally:
        if not opts.keep:
            shutil.rmtree(root)
    if opts.error_class:
        print(f"{within_class} rejected variants differ only within their exit-code class")
    print(f"{differing} of {sum(len(GROUPS[g]) for g in opts.groups)} variants differ")
    return 1 if differing else 0


if __name__ == "__main__":
    sys.exit(main())
