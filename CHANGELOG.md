# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- `ScenarioReductionSolver` has the int parameters `intAlgorithm`,
  `intShuffle` and `intSeed`, those of `set_algorithm()`, `set_shuffle()`
  and `set_seed()`, so that a `BlockSolverConfig` read from a file can say
  which method reduces the scenarios; the module ships `SRSCfg.txt` and
  `SRBSCfg-<method>.txt` for the four methods

- `CSSCScenarioReductionSolver` can be attached by a `BlockSolverConfig`,
  hence by `DiscreteScenarioSet::init_representative_pool()`: with no
  scenario applicator in the `ScenarioReductionBlock` it uses a copy of its
  own, with no father, of the `StochasticBlock` of the
  `TwoStageStochasticBlock`, the "extra" Configuration of its
  `ComputeConfig` is the `BlockSolverConfig` of `set_milp_config()`, and
  `intFixWithMod` and `dblMILPTimeLim` are the parameters of
  `set_fix_with_modification()` and `set_milp_time_limit()`; before,
  `set_Block()` threw unless `set_scenario_applicator()` had been called,
  which only code could do

### Changed

- the makefiles give the shared library of the module by default, a DLL on
  Windows, as CMake does, and its objects with `SMSppSTATIC` [see
  `lib/makefile-shared` of SMS++]

- the library is kept in whoever links it by a source that calls its
  `SMSpp_force_load_` function, the tests and the tools take the static
  libraries whole by the `WHOLE_ARCHIVE` feature of CMake and copy the DLLs
  next to them only where there are any, and the installed run-time path is
  the one of `smspp_install_rpath()`, with no test on the system or on the
  compiler [see `SMSppModule.cmake` of SMS++]; CMake 3.24 or later is needed

### Fixed

- `CSSCScenarioReductionSolver` `lock()`s the scenario applicator, which
  it wrote with no lock, by its identity while it writes it, from after the
  Solver of `set_milp_config()` is attached to the inner Block to before it
  is detached, and lends that identity to that Solver (`Solver::LentId`),
  which then finds the inner Block owned; `compute()` returns
  `kBlockLocked` if the applicator cannot be locked, and when the Solver of
  a scenario fails the applicator is given back, the identity taken back
  and the Solver detached, where it stayed attached; the unit test checks
  it with the `ProbeSolver` of `InnerBSCfg-probe.txt`

- the MILP of `CSSCScenarioReductionSolver` no longer leaks its `Variable`,
  its `Constraint` and its `Objective`, which an `AbstractBlock` does not
  delete unless it is told how to

- `CSSCScenarioReductionSolver::compute()` `read_lock()`s the
  `ScenarioReductionBlock` for the whole call by a `BlockLock`, unless its
  identity owns it already, as `ScenarioReductionSolver::compute()` does,
  where it took no lock, and returns `kBlockLocked` if it cannot be
  locked; the unit test checks it under a lock of another owner of its
  thread, and that the Block is given back when `compute()` throws

- `ScenarioReductionSolver::compute()` `read_lock()`s the
  `ScenarioReductionBlock` for the whole call by a `BlockLock`, unless its
  identity owns it already (as lent to it), as `Block.h` asks of a `Solver`
  that reads its `Block`, and returns `kBlockLocked` if it cannot be
  locked; the unit test checks that it waits for a lock of another thread,
  refuses one of another owner of its thread and goes on under its lent
  identity

- `ScenarioReductionSolver::set_Block()` and
  `CSSCScenarioReductionSolver::set_Block()` throw `std::invalid_argument`
  if a component of a scenario of the pool is not finite, and so does the
  computation of the Wasserstein distance of the reduction in
  `run_scenario_reduction_test()`, instead of giving NaN distances, which
  every comparison of the heuristics takes as false; the unit test checks it

- the parsing of the command line of `run_scenario_reduction_test()` throws
  `std::invalid_argument` on a wrong argument, and returns after printing
  the help, instead of ending the process by `exit()`;
  `run_scenario_reduction_test()` returns 1 and 0 in the two cases, as the
  process did

- `CSSCScenarioReductionSolver` counts the messages on the infeasible
  off-diagonal entries of the matrix of the costs in a `std::atomic`, so
  that two of them computing at once do not race on it

- `CSSCScenarioReductionSolver` removes and deletes the Solver that it
  registers to the inner Block and to the MILP of the CSSC, by applying
  the `clear()`-ed BlockSolverConfig again before deleting it; they were
  never deleted

- `ScenarioReductionSolver` keeps in view the `get_int_par()` by name, which
  the one by index it redefines hid when it is the static type of the call

- `ScenarioReductionSolver` and `CSSCScenarioReductionSolver` take K from
  `ScenarioReductionBlock::get_nb_reduced()` when `set_nb_reduced()` is not
  called, as when `DiscreteScenarioSet::init_representative_pool()` builds
  them out of a `BlockSolverConfig`: before, `compute()` threw there

- `CSSCScenarioReductionSolver` uses the probabilities of the pool of the
  `DiscreteScenarioSet`, which it ignored: the deviation of a scenario in
  the discrepancy of its cluster is weighted by them, and so are the
  probability of a representative and `get_var_value()`; with uniform
  probabilities nothing changes

- the driver of `ScenarioReductionCommon.h` keeps its command-line options
  in a `ScenarioReductionOptions`, rather than in a `ComputeConfig` built
  in code that no Solver reads, and no longer changes the Solver that the
  file of `-c` configures: the time limit (`-t`, removed) is a parameter of
  that file; the Solver of the heuristic methods is that of the
  `BlockSolverConfig` of `-R` (`SRBSCfg-<method>.txt` by default), rather
  than one constructed in code, which also gives it the shuffle of `-S`
  (removed, it was never passed on); `-m milp`, which ran Dupacova, is
  refused

- the `wasserstein_distance` and `wasserstein_ell_power` of the
  `ScenarioReductionMetrics` of the test driver are computed, as the
  ell-Wasserstein distance between the pool and the best distribution on
  the selected scenarios and its ell-th power, rather than left at 0; the
  `ell` reported is that of the `DiscreteScenarioSet`, 1 by default

- `ScenarioReductionSolver` and `CSSCScenarioReductionSolver` measure the
  distance between two scenarios as the Euclidean norm raised to the `ell`
  of the `DiscreteScenarioSet`, which they ignored, so that what they
  minimize or report is the distance whose exponent that `ell` declares;
  with the default 1 nothing changes

- the documentation of `ScenarioReductionSolver` gives the quantity that
  the four methods minimize, what each of them does, their sources
  (Dupacova, Groewe-Kuska and Roemisch 2003, Heitsch and Roemisch 2003) and
  the setters with their defaults, which are not parameters of a
  `ComputeConfig`; that of `CSSCScenarioReductionSolver` gives the MILP of
  Step 2, the full reference of Keutchayan, Ortmann and Rei (2023), the
  time limit, the two ways of `set_fix_with_modification()`, and says that
  `get_var_value()` is the Wasserstein measure, not the value of the MILP

## [0.5.0] - 2026-11-16


### Fixed

- the installed module `smspp.scenarioreductionsolver` could not be
  imported, since its package gave the interface of the module the target of
  the library by its name in the build tree, which an installed package does
  not have

## [0.4.0] - 2026-11-03

### Added

- the makefiles build the C++20 module `smspp.scenarioreductionsolver` when
  `SMSppMOD` is not empty (e.g., `make SMSppMOD=1`), with clang++ 16 or
  later [see `lib/makefile-mod` of SMS++]

- the C++20 module `smspp.scenarioreductionsolver`
  (`src/ScenarioReductionSolver.cppm`), which exports every name that the
  headers declare at namespace scope and re-exports
  `smspp.twostagestochasticblock`, so that a source file can write `import
  smspp.scenarioreductionsolver;` in place of the `#include` of the headers;
  it is built with the CMake option `SMSpp_BUILD_MODULE`, as the target
  `SMS++::ScenarioReductionSolver_module`

### Changed

- the scenario is given to the DataMapping as a span [see
  `DataMapping::set_data()`]

- the README leaves the channels that distribute SMS++ to the
  installation guide of the wiki (Installing-SMS++), keeping the names
  of the packages of the module

- the pipeline builds the module also with its makefiles, after CMake, and
  runs on a change of the makefiles too [see `ci/makefile` of the umbrella]

- `SMSpp_BUILD_MODULE` no longer stops the configuration when the C++20
  module cannot be built, i.e., with a CMake older than 3.28, a generator
  other than Ninja or Visual Studio, a compiler other than Clang 16 (with
  `clang-scan-deps`) or MSVC 19.34, or a module it imports that is not
  there: the option is turned off with a warning that says why, and the
  build goes on with the headers [see `cmake/CheckModule.cmake` of SMS++]

### Fixed

- on Windows, the executables that copy their DLLs next to themselves
  are linked one at a time (a job pool of Ninja), since two copies of the
  same DLL into one directory collided (e.g., with the clang++ of MSYS2)

- with the compilers of MinGW (MSYS2) the target asks whoever links it
  for the symbol that forces the module in, as with MSVC and on macOS:
  the linker imports a DLL only for the symbols asked for, so that a
  program that used none had the module left out and its classes
  missing from the factory

- the makefiles of the tests and of the tools build also with g++: they
  take the option that stops at the first error and the one of the
  debugging information, which clang++ and g++ spell differently
  (`-ferror-limit=1` and `-glldb` against `-fmax-errors=1` and `-ggdb`),
  from `SMSppSWERR` and `SMSppSWDBG` of `lib/makefile-OS` of SMS++

- the default extractor of the first-stage `ColVariable` of
  `CSSCScenarioReductionSolver` gives the elements of a here-and-now
  `AbstractPath` selecting an explicit, non-contiguous subset of a group,
  rather than the ones following the first element

## [0.3.0] - 2026-10-09

### Added

- `ScenarioReductionSolver_unit_test`, the four heuristics on small
  scenario sets whose reduction is known by construction: `K = N`, `K = 1`,
  identical scenarios, non-uniform weights and an invalid `K`

### Changed

- `ScenarioReductionSolver_test` is only the smoke test of the factory, and
  links nothing but the module: the reduction of the instance of a file,
  which needed the Block of the instance and a `:MILPSolver`, is
  `TSSB_scenred_test` of the `TwoStageStochasticBlock` suite of the tests

- the module calls `include(CTest)` as the others do, rather than
  `enable_testing()` right before its tests

- the makefile asks for `-O3 -DNDEBUG` and nothing else, the macro of the
  patch for `boost::any` on macOS having no reason to be there since there is
  no `boost::any` left in the core

- whoever links the module keeps it: the classes of a module register
  themselves in the factory from a static initialiser, and a linker that
  drops what looks unused takes the registration away with it, so the target
  now tells whoever links it to keep the symbol that forces the module in,
  and on ELF, where naming the symbol is not enough, the library as a whole

### Fixed

- the heuristics of `ScenarioReductionSolver` weighed every scenario 1/N
  whatever the probabilities of the `DiscreteScenarioSet`, so that the
  baseline did not pick the heaviest scenarios and the aggregated weights
  of the representatives were not the mass of their scenarios: they now
  read the weights of the pool

- on macOS a program linking the module lost the classes the module
  registers in the factories when the linker dropped the library, as it
  does under `-dead_strip_dylibs`, which conda sets: the target now asks the
  linker for the symbol that forces the module in (`-u`), which ld64,
  unlike the ELF linker, counts as a use of the library

## [0.2.0] - 2026-09-12

### Changed

- the version of the module is the git tag of its repository, or the
  VERSION.txt of a release tarball, and the shared library carries it: its
  SONAME is major.minor while the major is 0, and it is installed with an
  RPATH relative to itself, so that an installed tree keeps working wherever
  it is moved

### Fixed

- the CI moves the submodules of the umbrella it caches to the commits the
  umbrella pins, which `git pull` alone does not do, so it no longer builds
  the sources of whenever the cache was filled, as in every other module

- the test is registered with CTest, carrying the label the module CI selects
  it by, and with no instance to reduce it is the smoke test that the two
  Solver are in the factory

## [0.1.0] - 2026-07-15

### Added

- initial module skeleton generated from ModuleTemplate

- `ScenarioReductionSolver`, heuristic scenario reduction (Baseline, Dupacova,
  BestFit, FirstFit)

- `CSSCScenarioReductionSolver`, scenario reduction via Consistent Scenario
  Subset Clustering

[Unreleased]: https://gitlab.com/smspp/scenarioreductionsolver/-/compare/0.5.0...develop
[0.5.0]: https://gitlab.com/smspp/scenarioreductionsolver/-/compare/0.4.0...0.5.0
[0.4.0]: https://gitlab.com/smspp/scenarioreductionsolver/-/compare/0.3.0...0.4.0
[0.3.0]: https://gitlab.com/smspp/scenarioreductionsolver/-/compare/0.2.0...0.3.0
[0.2.0]: https://gitlab.com/smspp/scenarioreductionsolver/-/compare/0.1.0...0.2.0
[0.1.0]: https://gitlab.com/smspp/scenarioreductionsolver/-/tags/0.1.0
