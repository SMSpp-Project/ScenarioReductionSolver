# ScenarioReductionSolver

[![Pipeline](https://gitlab.com/smspp/scenarioreductionsolver/badges/develop/pipeline.svg)](https://gitlab.com/smspp/scenarioreductionsolver/-/pipelines?ref=develop)
[![Release](https://gitlab.com/smspp/scenarioreductionsolver/-/badges/release.svg)](https://gitlab.com/smspp/scenarioreductionsolver/-/releases)
[![Doxygen](https://img.shields.io/badge/docs-Doxygen-blue)](https://smspp.gitlab.io/smspp-project/)
[![Sphinx](https://img.shields.io/badge/docs-Sphinx-blue)](https://smspp.gitlab.io/smspp-project/sphinx/api/ScenarioReductionSolver/index.html)
[![Manual](https://img.shields.io/badge/docs-Manual-blue)](https://smspp.gitlab.io/smspp-project/manual/)
[![C++ Standard](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.cppreference.com/w/cpp/20)
[![License: LGPL v3](https://img.shields.io/badge/License-LGPL_v3-blue.svg)](https://www.gnu.org/licenses/lgpl-3.0)
[![Platforms](https://img.shields.io/badge/platform-Linux%20%7C%20macOS%20%7C%20Windows-lightgrey)](https://github.com/SMSpp-Project/smspp-project/actions/workflows/platforms.yml)

`ScenarioReductionSolver` is a SMS++ module providing :Solver classes for the
discrete scenario reduction problem: given a large set of weighted scenarios
of a stochastic optimization problem, select a smaller representative subset
that stays as close as possible, in the (weighted) Wasserstein sense, to the
full distribution.

The Solvers read the scenario vectors directly from the `DiscreteScenarioSet`
carried by a `ScenarioReductionBlock`, so they are independent of the concrete
problem the scenarios describe and apply unchanged to any stochastic model.

- `ScenarioReductionSolver` implements four heuristics selected at run time:
  Baseline selection by weight, Dupacova forward selection, and the BestFit
  and FirstFit local searches.
- `CSSCScenarioReductionSolver` implements Cost-Space Scenario Clustering (CSSC) algorithm. It groups scenarios based on their impact on the objective value in the cost space, such that scenarios with similar cost-space distances are clustered together.
  It needs the `TwoStageStochasticBlock` of the scenarios, which
  `DiscreteScenarioSet` hands to the `ScenarioReductionBlock` once given by
  its `set_Block()`, and writes the data of each scenario through its own
  copy of the `StochasticBlock` of that Block (or through the one of
  `ScenarioReductionBlock::set_scenario_applicator()`), so that it can be
  attached by a `BlockSolverConfig` read from a file: the
  `BlockSolverConfig` of its MILPs is the "extra" Configuration of its
  `ComputeConfig`, and `intFixWithMod` and `dblMILPTimeLim` are its
  parameters.


## Getting started

These instructions will let you build the `ScenarioReductionSolver` module on
your system.

The module also comes ready-made: on Ubuntu as `libsmspp-srs-dev`, in vcpkg as
`smspp[core,srs]`, and in the other channels that the [installation
guide](https://gitlab.com/smspp/smspp-project/-/wikis/Installing-SMS++) of
SMS++ lists. What follows is about building it yourself.

### Requirements

- The [SMS++ core library](https://gitlab.com/smspp/smspp) and its
  requirements.

- [SMS++ TwoStageStochasticBlock](https://gitlab.com/smspp/twostagestochasticblock)

### Build and install with CMake

Configure and build the library with:

```sh
mkdir build
cd build
cmake ..
cmake --build .
```

The library has the same configuration options of
[SMS++](https://gitlab.com/smspp/smspp-project/-/wikis/Customize-the-configuration).

Optionally, install the library in the system with:

```sh
cmake --install .
```

### Usage with CMake

After the library is built, you can use it in your CMake project with:

```cmake
find_package(ScenarioReductionSolver)
target_link_libraries(<my_target> SMS++::ScenarioReductionSolver)
```

### Build and install with makefiles

Carefully hand-crafted makefiles have also been developed for those unwilling
to use CMake. Makefiles build the executable in-source (in the same directory
tree where the code is) as opposed to out-of-source (in the copy of the
directory tree constructed in the build/ folder) and therefore it is more
convenient when having to recompile often, such as when developing/debugging
a new module, as opposed to the compile-and-forget usage envisioned by CMake.

Each executable using `ScenarioReductionSolver` has to include a "main makefile" of
the module, which typically is either [makefile-c](makefile-c) including all
necessary libraries comprised the "core SMS++" one, or
[makefile-s](makefile-s) including all necessary libraries but not the "core
SMS++" one (for the common case in which this is used together with other
modules that already include them). These in turn recursively include all the
required other makefiles, hence one should only need to edit the "main
makefile" for compilation type (C++ compiler and its options) and it all
should be good to go. In case some of the external libraries are not at their
default location, it should only be necessary to create the
`../extlib/makefile-paths` out of the `extlib/makefile-default-paths-*` for
your OS `*` and edit the relevant bits (commenting out all the rest).

Check the [SMS++ installation wiki](https://gitlab.com/smspp/smspp-project/-/wikis/Customize-the-configuration#location-of-external-libraries)
for further details.


## Getting help

If you need support, you want to submit bugs or propose a new feature, you
can [open a new issue](https://gitlab.com/smspp/scenarioreductionsolver/-/issues/new).


## Contributing

Please read [CONTRIBUTING.md](CONTRIBUTING.md) for details on our code of
conduct, and the process for submitting merge requests to us.


## Authors

### Current Lead Authors

- **Donato Meoli**  
  Dipartimento di Informatica  
  Università di Pisa

- **Minh Duc Pham**  
  Dipartimento di Informatica  
  Università di Pisa

- **Benoît Tran**  
  Dipartimento di Informatica  
  Università di Pisa

### Contributors

- **Donato Meoli**  
  Dipartimento di Informatica  
  Università di Pisa


## License

This code is provided free of charge under the [GNU Lesser General Public
License version 3.0](https://opensource.org/licenses/lgpl-3.0.html) -
see the [LICENSE](LICENSE) file for details.


## Disclaimer

The code is currently provided free of charge under an open-source license.
As such, it is provided "*as is*", without any explicit or implicit warranty
that it will properly behave or it will suit your needs. The Authors of
the code cannot be considered liable, either directly or indirectly, for
any damage or loss that anybody could suffer for having used it. More
details about the non-warranty attached to this code are available in the
license description file.
