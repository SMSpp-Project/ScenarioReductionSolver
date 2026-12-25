/*--------------------------------------------------------------------------*/
/*-------------------- File ScenarioReductionCommon.cpp --------------------*/
/*--------------------------------------------------------------------------*/
/** @file
 * Implementation of the shared scenario-reduction test driver. See
 * ScenarioReductionCommon.h for the architecture note (why this is free
 * functions + ProblemHooks rather than a class hierarchy).
 *
 * \author Benoît Tran \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 */
/*--------------------------------------------------------------------------*/

#include "ScenarioReductionCommon.h"
#include "CSSCScenarioReductionSolver.h"
#include "ScenarioReductionSolver.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>

#include "Configuration.h"
#include "Solver.h"

using namespace std;

namespace SMSpp_di_unipi_it {

/*--------------------------------------------------------------------------*/
/*---------------------------- internal helpers ----------------------------*/
/*--------------------------------------------------------------------------*/
namespace {

void print_help( const char * program_name )
{
 cout << "Usage: " << program_name << " [options]" << endl;
 cout << "\nGeneral Options:" << endl;
 cout << "  -i, --instance <path>      Path to problem instance file"
         " (required)" << endl;
 cout << "  -f, --scenario-file <path> Load pre-generated scenarios from file"
      << endl;
 cout << "  -v, --verbose <level>      Set verbosity level (0=silent,"
         " 1=normal, 2=detailed)" << endl;
 cout << "  -c, --solver-config <file> Solver config file (default:"
         " BSPar_HiGHS.txt)" << endl;
 cout << "  -h, --help                 Show this help message" << endl;
 cout << "\nScenario Options:" << endl;
 cout << "  -n, --full-scenarios <N>   Set number of full scenarios to use"
      << endl;
 cout << "                             (Default: use all from loaded file)"
      << endl;
 cout << "  -r, --reduced <number>     Set number of reduced scenarios"
         " (default: 3)" << endl;
 cout << "\nReduction Method Options:" << endl;
 cout << "  -m, --method <name>        Scenario reduction method:" << endl;
 cout << "                             baseline, dupacova (default), bestfit,"
         " firstfit, cssc" << endl;
 cout << "  -w, --warmstart <0|1>      Use warm start for local search"
         " (0=false, 1=true)" << endl;
 cout << "  -R, --reduction-config <f> BlockSolverConfig of the reduction"
         " Solver" << endl;
 cout << "                             (default: SRBSCfg-<method>.txt)"
      << endl;
 cout << "\nResults Cache Options:" << endl;
 cout << "  -s, --save-results         Save solution results to cache files"
      << endl;
 cout << "  -L, --load-results         Load pre-computed results from cache"
      << endl;
 cout << "  -d, --cache-dir <path>     Specify cache directory (default:"
         " ./cache/)" << endl;
 cout << "\nAnalysis Options:" << endl;
 cout << "  --skip-full                Skip solving the full N-scenario"
         " problem" << endl;
 cout << "  -p, --vpi                  Compute Value of Perfect Information"
      << endl;
 }

/*--------------------------------------------------------------------------*/

[[noreturn]] void bad_argument( const string & msg )
{
 throw( std::invalid_argument( "parse_arguments: " + msg ) );
 }

/*--------------------------------------------------------------------------*/

// returns false if the help is printed, throws std::invalid_argument on a
// wrong argument

bool parse_arguments( ScenarioReductionState & state , ProblemHooks & hooks ,
                      int argc , char * argv[] )
{
 for( int i = 1 ; i < argc ; ++i ) {
  string arg = argv[ i ];

  if( arg == "-h" || arg == "--help" ) {
   print_help( argv[ 0 ] );
   return( false );
   }
  else if( arg == "-i" || arg == "--instance" ) {
   if( i + 1 < argc )
    state.options.instance = std::string( argv[ ++i ] );
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-f" || arg == "--scenario-file" ) {
   if( i + 1 < argc )
    state.options.scenario_file = std::string( argv[ ++i ] );
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-v" || arg == "--verbose" ) {
   if( i + 1 < argc ) {
    int verbose = 0;
    try {
     verbose = stoi( argv[ ++i ] );
     }
    catch( const exception & e ) {
     bad_argument( "Invalid verbose level: " + string( argv[ i ] ) );
     }
    if( verbose < 0 || verbose > 2 )
     bad_argument( "Verbose level must be 0, 1, or 2" );
    state.options.verbose = verbose;
    }
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-n" || arg == "--full-scenarios" ) {
   if( i + 1 < argc ) {
    int full_num = 0;
    try {
     full_num = stoi( argv[ ++i ] );
     }
    catch( const exception & e ) {
     bad_argument( "Invalid number of full scenarios: " +
                   string( argv[ i ] ) );
     }
    if( full_num <= 0 )
     bad_argument( "Number of full scenarios must be positive" );
    state.options.full_num = full_num;
    }
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-r" || arg == "--reduced" ) {
   if( i + 1 < argc ) {
    int reduced_num = 0;
    try {
     reduced_num = stoi( argv[ ++i ] );
     }
    catch( const exception & e ) {
     bad_argument( "Invalid number of reduced scenarios: " +
                   string( argv[ i ] ) );
     }
    if( reduced_num <= 0 )
     bad_argument( "Number of reduced scenarios must be positive" );
    state.options.reduced_num = reduced_num;
    }
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-m" || arg == "--method" ) {
   if( i + 1 < argc ) {
    string method = argv[ ++i ];
    if( method != "baseline" && method != "dupacova" && method != "bestfit" &&
        method != "firstfit" && method != "cssc" ) {
     bad_argument( "Unknown reduction method: " + method +
                   "; valid methods: baseline, dupacova, bestfit,"
                   " firstfit, cssc" );
     }
    state.options.method = std::move( method );
    }
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-w" || arg == "--warmstart" ) {
   if( i + 1 < argc ) {
    string val = argv[ ++i ];
    state.options.warmstart = ( val == "1" || val == "true" ) ? 1 : 0;
    }
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-c" || arg == "--solver-config" ) {
   if( i + 1 < argc )
    state.options.solver_config = std::string( argv[ ++i ] );
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-R" || arg == "--reduction-config" ) {
   if( i + 1 < argc )
    state.options.reduction_config = std::string( argv[ ++i ] );
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-d" || arg == "--cache-dir" ) {
   if( i + 1 < argc ) {
    string cache_dir = argv[ ++i ];
    if( ! cache_dir.empty() && cache_dir.back() != '/' ) cache_dir += '/';
    state.options.cache_dir = std::move( cache_dir );
    }
   else {
    bad_argument( "Missing value after " + arg );
    }
   }
  else if( arg == "-s" || arg == "--save-results" )
   state.options.save_results = 1;
  else if( arg == "-L" || arg == "--load-results" )
   state.options.load_results = 1;
  else if( arg == "--skip-full" )
   state.options.skip_full = 1;
  else if( arg == "-p" || arg == "--vpi" )
   state.options.compute_vpi = 1;
  }

 if( state.options.instance.empty() ) {
  print_help( argv[ 0 ] );
  bad_argument( "Instance path is required (-i or --instance)" );
  }

 return( true );
 }

/*--------------------------------------------------------------------------*/

void print_configuration( ScenarioReductionState & state )
{
 if( state.options.verbose >= 1 ) {
  cout << "\nTest Configuration" << endl;
  cout << "  Instance.........: "
       << state.options.instance << endl;
  if( ! state.options.scenario_file.empty() )
   cout << "  Scenario file...: "
        << state.options.scenario_file << endl;
  if( state.options.full_num > 0 )
   cout << "  Full scenarios..: "
        << state.options.full_num << endl;
  cout << "  Reduced scenarios: "
       << state.options.reduced_num << endl;
  cout << "  Reduction method.: "
       << state.options.method << endl;
  cout << "  Verbose level....: "
       << state.options.verbose << endl;
  if( state.options.save_results ||
      state.options.load_results ) {
   cout << "  Cache directory.: "
        << state.options.cache_dir << endl;
   if( state.options.save_results )
    cout << "  Saving results.: enabled" << endl;
   if( state.options.load_results )
    cout << "  Loading results from cache: enabled" << endl;
   }
  if( state.options.compute_vpi )
   cout << "  Compute VPI....: enabled" << endl;
  if( state.options.skip_full )
   cout << "  Skip full solve: enabled" << endl;
  cout << "=== Scenario Reduction Test  ===" << endl;
  }
 }

/*--------------------------------------------------------------------------*/

std::string get_scenarios_directory( ProblemHooks & hooks )
{
 if( hooks.get_scenarios_directory )
  return( hooks.get_scenarios_directory() );
 return( "../scenarios/" + hooks.problem_type + "/" );
 }

/*--------------------------------------------------------------------------*/

std::string get_scenario_file( ProblemHooks & hooks ,
                               const std::string & instance_path )
{
 filesystem::path p( instance_path );
 return( get_scenarios_directory( hooks ) + p.stem().string() +
         "_scenarios.nc4" );
 }

/*--------------------------------------------------------------------------*/

std::string extract_instance_name( ScenarioReductionState & state ,
                                   const string & instance_path )
{
 filesystem::path p( instance_path );
 string filename = p.stem().string();
 if( instance_path.find( "Yang" ) != string::npos ) {
  filesystem::path parent = p.parent_path();
  if( parent.filename().string().find( "-" ) != string::npos ) {
   string result = "Yang" + filename;
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Extracted instance name from Yang path: " << result
         << " (from: " << instance_path << ")" << endl;
   return( result );
   }
  }
 if( state.options.verbose >= 2 )
  cout << "[DEBUG] Extracted instance name: " << filename
       << " (from: " << instance_path << ")" << endl;
 return( filename );
 }

/*--------------------------------------------------------------------------*/

string generate_cache_filename( ScenarioReductionState & state ,
                                bool is_full , bool is_anticipative )
{
 string inst   = extract_instance_name(
  state , state.options.instance );
 int    n      = state.options.full_num;
 int    m      = state.options.reduced_num;
 string method = state.options.method;
 stringstream ss;
 ss << state.options.cache_dir << inst;
 if( is_full )  ss << "_" << n;
 else           ss << "_" << n << "_" << m << "_" << method;
 if( is_anticipative ) ss << "_anticipative";
 ss << ".nc4";
 string result = ss.str();
 if( state.options.verbose >= 2 )
  cout << "[DEBUG] Generated cache filename: " << result
       << " (full=" << is_full << ", anticipative=" << is_anticipative
       << ")" << endl;
 return( result );
 }

/*--------------------------------------------------------------------------*/

string generate_reduction_cache_filename( ScenarioReductionState & state )
{
 string inst   = extract_instance_name(
  state , state.options.instance );
 int    n      = state.options.full_num;
 int    m      = state.options.reduced_num;
 string method = state.options.method;
 stringstream ss;
 ss << state.options.cache_dir << inst
    << "_" << n << "_" << m << "_" << method << "_reduction.nc4";
 string result = ss.str();
 if( state.options.verbose >= 2 )
  cout << "[DEBUG] Generated reduction cache filename: " << result << endl;
 return( result );
 }

/*--------------------------------------------------------------------------*/

void save_solution_cache( ScenarioReductionState & state ,
                         const string & filename ,
                         const SolutionResult & result )
{
 if( state.options.verbose >= 2 )
  cout << "    Saving solution result to cache: " << filename << endl;
 try {
  filesystem::path fp( filename );
  if( fp.has_parent_path() )
   filesystem::create_directories( fp.parent_path() );
  netCDF::NcFile file( filename , netCDF::NcFile::replace );
  file.putAtt( "objective" , netCDF::NcDouble() , result.objective );
  file.putAtt( "solved"    , netCDF::NcInt()    , result.solved ? 1 : 0 );
  file.putAtt( "time_ms"   , netCDF::NcInt64()  , result.time_ms );
  if( ! result.scenario_objectives.empty() ) {
   auto dim = file.addDim( "NumScenarios" ,
                           result.scenario_objectives.size() );
   file.addVar( "ScenarioObjectives" , netCDF::NcDouble() , dim )
       .putVar( result.scenario_objectives.data() );
   }
  file.close();
  if( state.options.verbose >= 2 )
   cout << "      Saved solution with objective=" << result.objective
        << ", time=" << result.time_ms << "ms" << endl;
  }
 catch( const exception & e ) {
  cerr << "Warning: Failed to save solution cache: " << e.what() << endl;
  }
 }

/*--------------------------------------------------------------------------*/

SolutionResult load_solution_cache( ScenarioReductionState & state ,
                                   const string & filename )
{
 if( state.options.verbose >= 2 )
  cout << "    Loading solution result from cache: " << filename << endl;
 if( ! filesystem::exists( filename ) )
  throw( runtime_error(
   "load_solution_cache: cache file not found: " + filename ) );
 SolutionResult result;
 netCDF::NcFile file( filename , netCDF::NcFile::read );
 file.getAtt( "objective" ).getValues( & result.objective );
 int si;
 file.getAtt( "solved" ).getValues( & si );
 result.solved = ( si != 0 );
 file.getAtt( "time_ms"   ).getValues( & result.time_ms );
 try {
  auto var = file.getVar( "ScenarioObjectives" );
  if( ! var.isNull() ) {
   size_t n = file.getDim( "NumScenarios" ).getSize();
   result.scenario_objectives.resize( n );
   var.getVar( result.scenario_objectives.data() );
   }
  }
 catch( ... ) {}
 file.close();
 if( state.options.verbose >= 2 )
  cout << "      Loaded solution with objective=" << result.objective
       << ", time=" << result.time_ms << "ms" << endl;
 return( result );
 }

/*--------------------------------------------------------------------------*/

void save_solutions_cache( ScenarioReductionState & state )
{
 if( ! state.options.save_results ) return;
 if( state.options.verbose >= 2 )
  cout << "[DEBUG] Saving cache files..." << endl;
 if( state.full_result.solved ) {
  string f = generate_cache_filename( state , true , false );
  save_solution_cache( state , f , state.full_result );
  if( state.options.verbose >= 2 )
   cout << "[DEBUG] Saved full extensive: " << f << endl;
  }
 if( state.reduced_result.solved ) {
  string f = generate_cache_filename( state , false , false );
  save_solution_cache( state , f , state.reduced_result );
  if( state.options.verbose >= 2 )
   cout << "[DEBUG] Saved reduced extensive: " << f << endl;
  }
 if( state.anticipative_full.solved ) {
  string f = generate_cache_filename( state , true , true );
  save_solution_cache( state , f , state.anticipative_full );
  if( state.options.verbose >= 2 )
   cout << "[DEBUG] Saved anticipative full: " << f << endl;
  }
 if( state.anticipative_reduced.solved ) {
  string f = generate_cache_filename( state , false , true );
  save_solution_cache( state , f , state.anticipative_reduced );
  if( state.options.verbose >= 2 )
   cout << "[DEBUG] Saved anticipative reduced: " << f << endl;
  }
 if( state.options.verbose >= 1 )
  cout << "  Saved results to cache" << endl;
 }

/*--------------------------------------------------------------------------*/

void save_reduction_solution( ScenarioReductionState & state ,
                             const string & filename ,
                             const ScenarioReductionMetrics & metrics )
{
 if( state.options.verbose >= 2 )
  cout << "[DEBUG] Saving reduction solution to cache: " << filename << endl;
 try {
  filesystem::path fp( filename );
  if( fp.has_parent_path() )
   filesystem::create_directories( fp.parent_path() );
  netCDF::NcFile file( filename , netCDF::NcFile::replace );
  file.putAtt( "reduction_time_ms" , netCDF::NcInt64() ,
               metrics.reduction_time_ms );
  file.putAtt( "ell"                  , netCDF::NcDouble() , metrics.ell );
  file.putAtt( "wasserstein_distance" , netCDF::NcDouble() ,
               metrics.wasserstein_distance );
  file.putAtt( "wasserstein_ell_power" , netCDF::NcDouble() ,
               metrics.wasserstein_ell_power );
  if( ! metrics.selected_indices.empty() ) {
   auto dim = file.addDim( "NumSelected" , metrics.selected_indices.size() );
   file.addVar( "SelectedIndices" , netCDF::NcInt()    , dim )
       .putVar( metrics.selected_indices.data() );
   if( ! metrics.probabilities.empty() )
    file.addVar( "Probabilities"  , netCDF::NcDouble() , dim )
        .putVar( metrics.probabilities.data() );
   }
  file.close();
  if( state.options.verbose >= 2 )
   cout << "[DEBUG] Saved reduction solution: "
        << metrics.selected_indices.size() << " scenarios selected, "
        << "Wasserstein distance=" << metrics.wasserstein_distance
        << ", time=" << metrics.reduction_time_ms << "ms" << endl;
  }
 catch( const exception & e ) {
  cerr << "Warning: Failed to save reduction solution cache: "
       << e.what() << endl;
  }
 }

/*--------------------------------------------------------------------------*/

ScenarioReductionMetrics load_reduction_solution(
 ScenarioReductionState & state , const string & filename )
{
 if( state.options.verbose >= 2 )
  cout << "[DEBUG] Loading reduction solution from cache: " << filename
       << endl;
 if( ! filesystem::exists( filename ) )
  throw( runtime_error(
   "load_reduction_solution: cache file not found: " + filename ) );
 ScenarioReductionMetrics metrics;
 netCDF::NcFile file( filename , netCDF::NcFile::read );
 file.getAtt( "reduction_time_ms"    ).getValues(
					      & metrics.reduction_time_ms );
 file.getAtt( "ell"                  ).getValues( & metrics.ell );
 file.getAtt( "wasserstein_distance" )
     .getValues( & metrics.wasserstein_distance );
 file.getAtt( "wasserstein_ell_power" )
     .getValues( & metrics.wasserstein_ell_power );
 try {
  auto vi = file.getVar( "SelectedIndices" );
  if( ! vi.isNull() ) {
   size_t n = file.getDim( "NumSelected" ).getSize();
   metrics.selected_indices.resize( n );
   vi.getVar( metrics.selected_indices.data() );
   auto vp = file.getVar( "Probabilities" );
   if( ! vp.isNull() ) {
    metrics.probabilities.resize( n );
    vp.getVar( metrics.probabilities.data() );
    }
   }
  }
 catch( ... ) {}
 file.close();
 if( state.options.verbose >= 2 )
  cout << "[DEBUG] Loaded reduction solution: "
       << metrics.selected_indices.size() << " scenarios, "
       << "Wasserstein distance=" << metrics.wasserstein_distance
       << ", time=" << metrics.reduction_time_ms << "ms" << endl;
 return( metrics );
 }

/*--------------------------------------------------------------------------*/

void apply_scenario_to_block( ScenarioReductionState & state ,
                             const std::vector< double > & scenario )
{
 if( ! state.stochastic_block )
  throw( runtime_error(
   "apply_scenario_to_block: StochasticBlock not initialized, ensure "
   "the TwoStageStochasticBlock is created first" ) );

 const auto & data_mappings = state.stochastic_block->get_data_mappings();
 Block * original_caller    = state.stochastic_block->get_inner_block();

 for( auto & mapping : data_mappings ) {
  mapping->set_caller( state.base_block );
  mapping->set_data( scenario , eNoBlck , eNoBlck );
  }
 for( auto & mapping : data_mappings )
  mapping->set_caller( original_caller );
 }

/*--------------------------------------------------------------------------*/

pair< double , bool > solve_block( ScenarioReductionState & state ,
                                   Block * block )
{
 try {
  auto cfg = Configuration::deserialize(
   state.options.solver_config );
  auto * bsc = dynamic_cast< BlockSolverConfig * >( cfg );
  if( ! bsc ) {
   delete cfg;
   return( std::make_pair( 0.0 , false ) );
   }
  bsc->apply( block );
  if( ! block->get_registered_solvers().empty() ) {
   auto solver = block->get_registered_solvers().front();
   int result = solver->compute( false );
   if( result == Solver::kOK ) {
    double obj = solver->get_ub();
    delete cfg;
    return( std::make_pair( obj , true ) );
    }
   }
  delete cfg;
  }
 catch( const exception & ) {}
 return( std::make_pair( 0.0 , false ) );
 }

/*--------------------------------------------------------------------------*/

SolutionResult compute_extensive_form( ScenarioReductionState & state ,
                                      TwoStageStochasticBlock * tss_block )
{
 SolutionResult result;
 try {
  auto * bsc = dynamic_cast< BlockSolverConfig * >(
   Configuration::deserialize(
    state.options.solver_config ) );
  if( ! bsc )
   throw( runtime_error(
    "compute_extensive_form: failed to load solver configuration" ) );
  bsc->apply( tss_block );

  if( ! tss_block->get_registered_solvers().empty() ) {
   auto solver = tss_block->get_registered_solvers().front();

   auto solve_start = chrono::high_resolution_clock::now();
   int  solve_result = solver->compute( false );
   auto solve_end   = chrono::high_resolution_clock::now();
   result.time_ms = chrono::duration_cast< chrono::microseconds >(
    solve_end - solve_start ).count();

   if( solve_result == Solver::kOK ) {
    result.objective = solver->get_ub();
    result.solved    = true;
    if( state.options.verbose >= 2 )
     cout << "    Objective (expected): " << fixed << setprecision( 2 )
          << result.objective << "\n    Time: " << result.time_ms
          << " us" << endl;
    }
   else if( state.options.verbose >= 1 ) {
    cout << "    Failed to solve (status: " << solve_result;
    if( solve_result == Solver::kInfeasible )
     cout << " - Problem is infeasible";
    else if( solve_result == Solver::kUnbounded )
     cout << " - Problem is unbounded";
    else if( solve_result == Solver::kError )
     cout << " - Solver error";
    else if( solve_result == Solver::kStopTime )
     cout << " - Time limit reached";
    else if( solve_result == Solver::kStopIter )
     cout << " - Iteration limit reached";
    else if( solve_result == Solver::kLowPrecision )
     cout << " - Low precision solution";
    cout << ")" << endl;
    }
   }
  delete bsc;
  }
 catch( const exception & e ) {
  if( state.options.verbose >= 1 )
   cout << "    Error: " << e.what() << endl;
  }
 return( result );
 }

/*--------------------------------------------------------------------------*/

SolutionResult solve_anticipative_solution( ScenarioReductionState & state )
{
 SolutionResult result;
 auto selected_indices = state.scenario_set->get_selected_scenarios();
 auto pool_weights     = state.scenario_set->get_pool_weights();
 size_t scenario_size  = state.scenario_set->get_scenarioSize();

 for( size_t i = 0 ; i < selected_indices.size() ; ++i ) {
  vector< double > scenario( scenario_size );
  for( size_t j = 0 ; j < scenario_size ; ++j )
   scenario[ j ] = state.scenario_set->get_scenario_value(
    selected_indices[ i ] , j );
  apply_scenario_to_block( state , scenario );
  auto [ obj , solved ] = solve_block( state , state.base_block );
  if( solved )
   result.scenario_objectives.push_back( obj );
  else {
   result.solved = false;
   return( result );
   }
  }

 if( ! result.scenario_objectives.empty() ) {
  double ws = 0.0;
  for( size_t i = 0 ; i < result.scenario_objectives.size() ; ++i )
   ws += result.scenario_objectives[ i ] * pool_weights[ i ];
  result.objective = ws;
  result.solved    = true;
  }
 return( result );
 }

/*--------------------------------------------------------------------------*/

void load( ScenarioReductionState & state , ProblemHooks & hooks )
{
 if( state.options.verbose >= 1 )
  cout << "\nLoading base instance" << endl;

 hooks.load_problem_instance(
  state , state.options.instance );

 if( ! state.base_block )
  throw( runtime_error(
   "load: failed to load base block from " +
   state.options.instance ) );
 if( ! state.stochastic_block )
  throw( runtime_error(
   "load: failed to create stochastic block for " +
   state.options.instance ) );

 if( state.options.verbose >= 1 )
  cout << "\nLoading scenarios" << endl;

 string scenario_file;
 if( ! state.options.scenario_file.empty() ) {
  scenario_file = state.options.scenario_file;
  if( state.options.verbose >= 2 )
   cout << "  Using user-specified scenario file: " << scenario_file << endl;
  }
 else {
  scenario_file = get_scenario_file(
   hooks , state.options.instance );
  if( state.options.verbose >= 2 )
   cout << "  Using scenario file: " << scenario_file << endl;
  }

 try {
  netCDF::NcFile file( scenario_file , netCDF::NcFile::read );
  state.scenario_set = std::make_unique< DiscreteScenarioSet >();
  state.scenario_set->deserialize( file );
  file.close();

  size_t total = state.scenario_set->get_nbScenarios();
  state.dimension_scenario = state.scenario_set->get_scenarioSize();

  if( state.options.full_num > 0 ) {
   if( static_cast< size_t >(
        state.options.full_num ) <= total ) {
    state.scenario_set->init_representative_pool(
     state.options.full_num );
    }
   else {
    if( state.options.verbose >= 1 )
     cout << "  Warning: Requested "
          << state.options.full_num
          << " scenarios but file only contains " << total
          << "; using all" << endl;
    state.options.full_num = static_cast< int >( total );
    state.scenario_set->init_representative_pool(
     state.options.full_num );
    }
   }
  else {
   state.options.full_num = static_cast< int >( total );
   state.scenario_set->init_representative_pool(
    state.options.full_num );
   }

  }
 catch( const netCDF::exceptions::NcException & e ) {
  throw( runtime_error(
   "load: failed to load scenarios from: " + scenario_file + "\n\n"
   "Scenarios must be pre-generated before running tests.\n"
   "  1. Generate scenarios using the problem-specific generator\n"
   "  2. Place scenarios in: " + get_scenarios_directory( hooks ) + "\n"
   "  3. Use naming convention: <instance_name>_scenarios.nc4\n"
   "  4. Or specify a custom scenario file with -f option\n\n"
   "NetCDF error: " + e.what() ) );
  }
 catch( const std::exception & e ) {
  throw( runtime_error(
   "load: failed to load scenarios from: " + scenario_file + "\n\n"
   "Scenarios must be pre-generated. Use the problem-specific generator\n"
   "or specify a valid scenario file with the -f option.\n\n"
   "Error: " + e.what() ) );
  }

 if( state.options.verbose >= 1 ) {
  cout << "  Loaded instance" << endl;
  cout << "    Scenario dimension: " << state.dimension_scenario << endl;
  }

 if( state.options.reduced_num >
     state.options.full_num )
  throw( runtime_error(
   "Error: Number of reduced scenarios (" +
   to_string( state.options.reduced_num ) +
   ") cannot exceed total scenarios (" +
   to_string( state.options.full_num ) + ")" ) );
 }

/*--------------------------------------------------------------------------*/

void solve_scenario_reduction( ScenarioReductionState & state ,
                               ProblemHooks & hooks )
{
 const int    K      = state.options.reduced_num;
 const string method = state.options.method;

 if( state.options.verbose >= 1 )
  cout << "\nPerforming scenario reduction:\n"
       << "  Reducing from " <<
       state.options.full_num
       << " to " << K << " scenarios using " << method << " method..." << endl;

 // ---- Try to load cached reduction solution ---------------------------
 if( state.options.load_results ) {
  try {
   string cache = generate_reduction_cache_filename( state );
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Attempting to load reduction solution from cache: "
         << cache << endl;
   state.reduction_metrics = load_reduction_solution( state , cache );
   if( ! state.reduction_metrics.selected_indices.empty() ) {
    if( state.options.verbose >= 1 ) {
     cout << "  Loaded reduction solution metadata from cache" << endl;
     cout << "  Selected " << state.reduction_metrics.selected_indices.size()
          << " scenarios" << endl;
     cout << "  Wasserstein distance: "
          << state.reduction_metrics.wasserstein_distance << endl;
     cout << "  Note: Will need to recompute reduction for exact indices"
          << endl;
     }
    }
   }
  catch( const exception & e ) {
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Could not load reduction solution: " << e.what() << endl;
   if( state.options.verbose >= 1 )
    cout << "  Computing scenario reduction..." << endl;
   }
  }

 auto reduction_start = chrono::high_resolution_clock::now();

 // ---- Build ScenarioReductionBlock via hook ----------------------------
 auto srb = hooks.create_srb( state , K , method );

 // ---- Attach solver and run ---------------------------------------------
 if( method == "cssc" ) {
  auto * bsc = dynamic_cast< BlockSolverConfig * >(
   Configuration::deserialize( state.options.solver_config ) );
  if( ! bsc )
   throw( runtime_error(
    "solve_scenario_reduction: failed to load solver config for CSSC" ) );
  if( ! hooks.run_cssc ) {
   delete bsc;  // caller-transferred ownership; release on this error path
   throw( std::logic_error(
    "solve_scenario_reduction: method 'cssc' requested but hooks.run_cssc "
    "is not set (a problem-specific VarExtractor is required)." ) );
   }
  hooks.run_cssc( state , srb.get() , bsc , K );
  }
 else {
  // the distribution-driven heuristics, read from the DiscreteScenarioSet:
  // the Solver and its parameters (the method among them) come from the
  // BlockSolverConfig of -R, K from the ScenarioReductionBlock
  const string file = state.options.reduction_config.empty() ?
                      "SRBSCfg-" + method + ".txt" :
                      state.options.reduction_config;
  std::unique_ptr< Configuration > cfg( Configuration::deserialize( file ) );
  auto * bsc = dynamic_cast< BlockSolverConfig * >( cfg.get() );
  if( ! bsc )
   throw( runtime_error( "solve_scenario_reduction: " + file +
                         " is not a BlockSolverConfig" ) );
  srb->set_nb_reduced( K );
  bsc->apply( srb.get() );
  if( srb->get_registered_solvers().empty() )
   throw( runtime_error( "solve_scenario_reduction: " + file +
                         " registers no Solver" ) );
  auto solver = srb->get_registered_solvers().front();
  const int status = solver->compute();
  if( status != Solver::kOK )
   throw( runtime_error( "solve_scenario_reduction: the reduction Solver "
                         "returned " + std::to_string( status ) ) );
  solver->get_var_solution();
  bsc->clear();
  bsc->apply( srb.get() );
  }

 auto reduction_end = chrono::high_resolution_clock::now();
 state.reduction_metrics.reduction_time_ms =
  chrono::duration_cast< chrono::microseconds >(
   reduction_end - reduction_start ).count();

 // ---- Read solution from SRB and rebuild scenario_set -----------------
 const auto & sol = srb->get_solution();
 if( ! sol.is_set() )
  throw( runtime_error(
   "solve_scenario_reduction: solver did not write solution into "
   "ScenarioReductionBlock" ) );

 const auto & sel = sol.selected_indices;
 const auto & wts = sol.weights;
 const int    Ks  = static_cast< int >( sel.size() );

 state.reduction_metrics.selected_indices.clear();
 state.reduction_metrics.probabilities.clear();
 for( int p = 0 ; p < Ks ; ++p ) {
  state.reduction_metrics.selected_indices.push_back(
   static_cast< int >( sel[ p ] ) );
  state.reduction_metrics.probabilities.push_back( wts[ p ] );
  }
 state.reduction_metrics.ell = state.scenario_set->get_ell();

 // ell-Wasserstein distance between the distribution of the pool and the
 // best one supported on the representatives: every scenario of the pool
 // moves its probability to the nearest representative, hence
 // W_ell^ell = sum_i p_i min_{j in R} ||xi_i - xi_j||_2^ell
 {
  const auto & dss  = *state.scenario_set;
  const double ell  = dss.get_ell();
  const auto   pool = dss.get_selected_scenarios();
  const auto   pw   = dss.get_pool_weights();
  const auto   dim  = dss.get_scenarioSize();
  const bool   uniform = ( pw.size() != pool.size() );
  auto check_finite = [ & ]( DiscreteScenarioSet::ScenarioIndex k ) {
   for( DiscreteScenarioSet::ScenarioSize d = 0 ; d < dim ; ++d )
    if( ! std::isfinite( dss.get_scenario_value( k , d ) ) )
     throw( invalid_argument( "solve_scenario_reduction: component " +
                              std::to_string( d ) + " of scenario " +
                              std::to_string( k ) + " is not finite" ) );
   };
  for( auto k : pool )
   check_finite( k );
  for( auto k : sel )
   check_finite( k );
  double w_ell = 0.0;
  for( std::size_t i = 0 ; i < pool.size() ; ++i ) {
   double min_c = std::numeric_limits< double >::infinity();
   for( int p = 0 ; p < Ks ; ++p ) {
    double d2 = 0.0;
    for( DiscreteScenarioSet::ScenarioSize d = 0 ; d < dim ; ++d ) {
     const double dd = dss.get_scenario_value( pool[ i ] , d )
                     - dss.get_scenario_value( sel[ p ] , d );
     d2 += dd * dd;
     }
    min_c = std::min( min_c , std::pow( d2 , ell / 2 ) );
    }
   w_ell += ( uniform ? 1.0 / pool.size() : pw[ i ] ) * min_c;
   }
  state.reduction_metrics.wasserstein_ell_power = w_ell;
  state.reduction_metrics.wasserstein_distance = std::pow( w_ell , 1 / ell );
  }

 // Rebuild scenario_set with only the K selected scenarios + weights
 const size_t sc_dim = state.scenario_set->get_scenarioSize();
 std::vector< std::vector< double > > red_sc;
 std::vector< double >                red_wt;
 red_sc.reserve( Ks );
 red_wt.reserve( Ks );
 for( int p = 0 ; p < Ks ; ++p ) {
  std::vector< double > sv( sc_dim );
  for( DiscreteScenarioSet::ScenarioSize d = 0 ; d < sc_dim ; ++d )
   sv[ d ] = state.scenario_set->get_scenario_value( sel[ p ] , d );
  red_sc.push_back( sv );
  double w = wts[ p ];
  red_wt.push_back( w > 0.0 ? w : 1.0 / Ks );
  }
 double wsum = 0.0;
 for( double w : red_wt ) wsum += w;
 if( wsum > 0.0 )
  for( double & w : red_wt )
   w /= wsum;

 state.scenario_set = std::make_unique< DiscreteScenarioSet >();
 state.scenario_set->load_from_memory( red_sc , red_wt );
 state.scenario_set->init_representative_pool(
  static_cast< DiscreteScenarioSet::ScenarioIndex >( Ks ) );

 if( state.options.verbose >= 1 ) {
  cout << "  Scenario reduction completed in "
       << state.reduction_metrics.reduction_time_ms << " us" << endl;
  cout << "  Selected " << Ks << " scenarios" << endl;
  }

 // Save to cache
 if( state.options.save_results ) {
  try {
   save_reduction_solution( state ,
                            generate_reduction_cache_filename( state ) ,
                             state.reduction_metrics );
   if( state.options.verbose >= 1 )
    cout << "  Saved reduction solution to cache" << endl;
   }
  catch( const exception & e ) {
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Failed to save reduction solution: " << e.what() << endl;
   }
  }
 }

/*--------------------------------------------------------------------------*/

void solve_stochastic_problem( ScenarioReductionState & state ,
                               ProblemHooks & hooks )
{
 if( state.options.verbose >= 1 )
  cout << "\nSolving stochastic problem" << endl;

 size_t current_scenarios = state.scenario_set->get_poolSize();
 bool   is_full = ( current_scenarios ==
  static_cast< size_t >( state.options.full_num ) );

 // ---- Try to load cached results --------------------------------------
 if( state.options.load_results ) {
  try {
   string cache_file = generate_cache_filename( state , is_full , false );
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Attempting to load cache: " << cache_file << endl;
   if( is_full )
    state.full_result    = load_solution_cache( state , cache_file );
   else
    state.reduced_result = load_solution_cache( state , cache_file );
   if( state.options.verbose >= 1 )
    cout << "  Loaded pre-computed results from cache: " << cache_file << endl;
   return;
   }
  catch( const exception & e ) {
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Cache load failed: " << e.what() << endl;
   if( state.options.verbose >= 1 )
    cout << "  Could not load cached results, computing..." << endl;
   }
  }

 if( state.options.verbose >= 1 )
  cout << "  Solving stochastic problem with " << current_scenarios
       << " scenarios:" << endl;

 //  Build TSSB via hook
 const string tmp = is_full ? "/tmp/abs_tssb_full.nc4"
                             : "/tmp/abs_tssb_red.nc4";
 auto tss_block = hooks.build_tssb_for_current_pool( state , tmp );

 SolutionResult res = compute_extensive_form( state , tss_block.get() );
 if( is_full ) state.full_result    = res;
 else          state.reduced_result = res;
 }

/*--------------------------------------------------------------------------*/

void solve_anticipative( ScenarioReductionState & state )
{
 if( ! state.options.compute_vpi ) return;

 if( state.options.verbose >= 1 )
  cout << "\nComputing anticipative solutions:" << endl;

 if( state.options.load_results ) {
  bool loaded_full = false , loaded_reduced = false;
  if( state.options.verbose >= 2 )
   cout << "[DEBUG] Checking for cached anticipative solutions..." << endl;

  try {
   string f = generate_cache_filename( state , true , true );
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Trying to load: " << f << endl;
   state.anticipative_full = load_solution_cache( state , f );
   loaded_full = true;
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Successfully loaded anticipative full from cache" << endl;
   }
  catch( const exception & e ) {
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Anticipative full not in cache: " << e.what() << endl;
   }

  try {
   string f = generate_cache_filename( state , false , true );
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Trying to load: " << f << endl;
   state.anticipative_reduced = load_solution_cache( state , f );
   loaded_reduced = true;
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Successfully loaded anticipative reduced from cache"
         << endl;
   }
  catch( const exception & e ) {
   if( state.options.verbose >= 2 )
    cout << "[DEBUG] Anticipative reduced not in cache: " << e.what() << endl;
   }

  if( ( loaded_full || loaded_reduced )
      && state.options.verbose >= 1 )
   cout << "  Loaded pre-computed anticipative solutions from cache "
        << "(full: " << ( loaded_full ? "yes" : "no" )
        << ", reduced: " << ( loaded_reduced ? "yes" : "no" ) << ")" << endl;
  else if( state.options.verbose >= 1 )
   cout << "  Could not load cached anticipative solutions, computing..."
        << endl;
  }

 if( ! state.scenario_set->is_pool_initialized() )
  throw( runtime_error( "solve_anticipative: pool not initialized" ) );

 size_t current_pool_size = state.scenario_set->get_poolSize();
 bool is_full_pool    = ( current_pool_size ==
  static_cast< size_t >( state.options.full_num ) );
 bool is_reduced_pool = ( current_pool_size ==
  static_cast< size_t >(
   state.options.reduced_num ) );

 state.scenario_set->reset_pool();

 if( is_full_pool ) {
  if( ! state.anticipative_full.solved ) {
   if( state.options.verbose >= 1 )
    cout << "  Computing anticipative solution for full scenario set ("
         << current_pool_size << " scenarios)..." << endl;
   state.anticipative_full = solve_anticipative_solution( state );
   }
  }
 else if( is_reduced_pool ) {
  if( ! state.anticipative_reduced.solved ) {
   if( state.options.verbose >= 1 )
    cout << "  Computing anticipative solution for reduced scenario set ("
         << current_pool_size << " scenarios)..." << endl;
   state.anticipative_reduced = solve_anticipative_solution( state );
   }
  }
 else {
  if( state.options.verbose >= 1 )
   cout << "  Warning: Current pool size (" << current_pool_size
        << ") doesn't match full ("
        << state.options.full_num
        << ") or reduced ("
        << state.options.reduced_num
        << ") - skipping anticipative computation" << endl;
  return;
  }

 if( state.options.verbose >= 1 ) {
  if( is_full_pool && state.anticipative_full.solved )
   cout << "  Full anticipative objective: " << fixed << setprecision( 2 )
        << state.anticipative_full.objective << endl;
  else if( is_reduced_pool && state.anticipative_reduced.solved )
   cout << "  Reduced anticipative objective: " << fixed << setprecision( 2 )
        << state.anticipative_reduced.objective << endl;
  }
 }

/*--------------------------------------------------------------------------*/

void print_results( ScenarioReductionState & state )
{
 if( state.options.verbose < 1 ) return;

 cout << "\n========== RESULTS ==========" << endl;
 cout << "Instance..........: "
      << state.options.instance << endl;
 cout << "Scenario dimension: " << state.dimension_scenario << endl;

 cout << "\nScenarios" << endl;
 cout << "  Full............: "
      << state.options.full_num << endl;
 cout << "  Reduced.........: "
      << state.options.reduced_num << endl;
 cout << "  Reduction method: "
      << state.options.method << endl;

 cout << "\nTiming" << endl;
 cout << "  Reduction time.: "
      << state.reduction_metrics.reduction_time_ms << " us" << endl;
 if( state.full_result.solved )
  cout << "  Full solve time: " << state.full_result.time_ms << " us" << endl;
 if( state.reduced_result.solved )
  cout << "  Reduced solve t: "
       << state.reduced_result.time_ms << " us" << endl;

 cout << "\nObjectives" << endl;
 if( state.full_result.solved )
  cout << "  Full...: "
       << fixed << setprecision( 2 ) << state.full_result.objective << endl;
 else
  cout << "  Full...: NOT SOLVED" << endl;
 if( state.reduced_result.solved )
  cout << "  Reduced: " << fixed << setprecision( 2 )
       << state.reduced_result.objective << endl;
 else
  cout << "  Reduced: NOT SOLVED" << endl;

 if( state.full_result.solved && state.reduced_result.solved ) {
  double diff = abs( state.reduced_result.objective -
                     state.full_result.objective );
  double rel  = diff / abs( state.full_result.objective ) * 100.0;
  cout << "  Gap (absolute): " << fixed << setprecision( 4 ) << diff
       << "  (" << setprecision( 6 ) << rel << "%)" << endl;
  }
 else if( state.reduced_result.solved )
  cout << "  Gap (absolute): n/a (full not solved - omit --skip-full to "
          "compute the gap)" << endl;

 if( state.options.compute_vpi &&
     ( state.anticipative_full.solved ||
       state.anticipative_reduced.solved ) ) {
  cout << "\nValue of Perfect Information" << endl;
  if( state.anticipative_full.solved && state.full_result.solved ) {
   double vpi = state.full_result.objective -
                state.anticipative_full.objective;
   cout << "  Full scenarios" << endl;
   cout << "    Stochastic......: " << fixed << setprecision( 2 )
        << state.full_result.objective << endl;
   cout << "    Anticipative....: " << fixed << setprecision( 2 )
        << state.anticipative_full.objective << endl;
   cout << "    Value Perf. Info: " << fixed << setprecision( 2 ) << vpi;
   if( vpi < 0 ) cout << " (WARNING: negative VPI indicates potential issue)";
   cout << endl;
   }
  if( state.anticipative_reduced.solved && state.reduced_result.solved ) {
   double vpi = state.reduced_result.objective -
                state.anticipative_reduced.objective;
   cout << "  Reduced scenarios" << endl;
   cout << "    Stochastic..: " << fixed << setprecision( 2 )
        << state.reduced_result.objective << endl;
   cout << "    Anticipative: " << fixed << setprecision( 2 )
        << state.anticipative_reduced.objective << endl;
   cout << "    VPI.........: " << fixed << setprecision( 2 ) << vpi;
   if( vpi < 0 ) cout << " (WARNING: negative VPI indicates potential issue)";
   cout << endl;
   }
      }

 if( state.options.verbose >= 2 ) {
  cout << "\nSelected scenarios and weights:" << endl;
  auto pool_weights = state.scenario_set->get_pool_weights();
  cout << "  Indices: ";
  for( int idx : state.reduction_metrics.selected_indices )
   cout << setw( 8 ) << idx;
  cout << endl;
  cout << "  Weights: ";
  for( double weight : pool_weights )
   cout << setw( 8 ) << fixed << setprecision( 4 ) << weight;
  cout << endl;
  }

 cout << "\n=============================" << endl;
 }

}  // end( anonymous namespace )

/*--------------------------------------------------------------------------*/
/*---------------------- run_scenario_reduction_test -----------------------*/
/*--------------------------------------------------------------------------*/

int run_scenario_reduction_test( int argc , char * argv[] ,
                                 ProblemHooks hooks )
{
 try {
  ScenarioReductionState state;

  if( ! parse_arguments( state , hooks , argc , argv ) )
   return( 0 );

  print_configuration( state );

  load( state , hooks );

  if( ! state.options.skip_full )
   solve_stochastic_problem( state , hooks );

  solve_anticipative( state );

  solve_scenario_reduction( state , hooks );

  solve_stochastic_problem( state , hooks );

  solve_anticipative( state );

  save_solutions_cache( state );

  print_results( state );

  return( 0 );

  }
 catch( const exception & e ) {
  cerr << "Error: " << e.what() << endl;
  return( 1 );
  }
 }

/*--------------------------------------------------------------------------*/
}  // end( namespace SMSpp_di_unipi_it )

/*--------------------------------------------------------------------------*/
/*------------------ End File ScenarioReductionCommon.cpp ------------------*/
/*--------------------------------------------------------------------------*/
