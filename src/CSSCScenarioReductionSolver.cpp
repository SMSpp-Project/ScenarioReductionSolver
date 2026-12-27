/*--------------------------------------------------------------------------*/
/*------------------ File CSSCScenarioReductionSolver.cpp ------------------*/
/*--------------------------------------------------------------------------*/
/** @file
 * Implementation of CSSCScenarioReductionSolver: the Cost-Space Scenario
 * Clustering (CSSC), applied to reduce a pool of N scenarios of a
 * two-stage stochastic program down to K representative ones.
 *
 * \author Minh Duc Pham \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 */
/*--------------------------------------------------------------------------*/

#include "CSSCScenarioReductionSolver.h"

#include "AbstractBlock.h"
#include "AbstractPath.h"
#include "ColVariable.h"
#include "FRealObjective.h"
#include "FRowConstraint.h"
#include "LinearFunction.h"
#include "Modification.h"
#include "SMSnetCDF.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <numeric>
#include <unordered_set>

using namespace SMSpp_di_unipi_it;

SMSpp_insert_in_factory_cpp_1( CSSCScenarioReductionSolver );

/*--------------------------------------------------------------------------*/
/*------------------------------- set_Block --------------------------------*/
/*--------------------------------------------------------------------------*/

void CSSCScenarioReductionSolver::set_Block( Block * block )
{
 std::lock_guard< std::recursive_mutex > lock( f_mutex );

 if( block == f_Block ) return;

 Solver::set_Block( block );
 f_stoch_applicator = nullptr;
 f_own_applicator.reset();
 if( ! f_Block ) return;

 auto * srb = dynamic_cast< ScenarioReductionBlock * >( f_Block );
 if( ! srb )
  throw( std::invalid_argument(
   "CSSCScenarioReductionSolver::set_Block: "
   "block must be a ScenarioReductionBlock" ) );

 f_tssb = dynamic_cast< TwoStageStochasticBlock * >(
  srb->get_stochastic_block() );
 if( ! f_tssb )
  throw( std::invalid_argument(
   "CSSCScenarioReductionSolver::set_Block: "
   "ScenarioReductionBlock must contain a TwoStageStochasticBlock" ) );

 if( auto applicator = srb->get_scenario_applicator() ) {
  f_stoch_applicator = dynamic_cast< StochasticBlock * >( applicator );
  if( ! f_stoch_applicator )
   throw( std::invalid_argument(
     "CSSCScenarioReductionSolver::set_Block: the scenario applicator of "
     "the ScenarioReductionBlock is not a StochasticBlock" ) );
  }
 else {
  // a copy of the StochasticBlock of the TwoStageStochasticBlock, read back
  // from the "StochasticBlock" group of an image of the latter, with no
  // father, so that what Step 1 writes into it reaches nobody else
  NcMemFile::Image image;
  static_cast< const Block * >( f_tssb )->serialize( image , eBlockFile );
  {
   NcMemFile file( image );
   f_own_applicator.reset( Block::new_Block(
     file.getGroup( "Block_0" ).getGroup( "StochasticBlock" ) , nullptr ) );
   }
  f_stoch_applicator =
    dynamic_cast< StochasticBlock * >( f_own_applicator.get() );
  if( ( ! f_stoch_applicator ) || ( ! f_stoch_applicator->get_inner_block() ) )
   throw( std::invalid_argument(
     "CSSCScenarioReductionSolver::set_Block: no StochasticBlock with an "
     "inner Block in the TwoStageStochasticBlock" ) );

  // the DataMapping are resolved against the inner Block of the copy, as
  // a mapping of the inner Block itself (empty path) is not resolved when
  // the StochasticBlock is read with no father
  for( const auto & m : f_stoch_applicator->get_data_mappings() )
   m->set_caller_from_reference( f_stoch_applicator->get_inner_block() );
  }

 auto * dss = dynamic_cast< DiscreteScenarioSet * >(
  srb->get_scenario_generator() );
 if( ! dss )
  throw( std::invalid_argument(
   "CSSCScenarioReductionSolver::set_Block: "
   "ScenarioGenerator must be a DiscreteScenarioSet" ) );

 const int N = static_cast< int >( dss->get_poolSize() );

 // Build pool_map: relative index [0..N-1] -> absolute DSS scenario index
 const auto pool = dss->get_selected_scenarios();
 f_pool_map.assign( pool.begin() , pool.end() );

 f_N = N;

 // the probabilities of the pool, normalised by the DiscreteScenarioSet,
 // uniform if the pool is not the one read above
 const auto pw = dss->get_pool_weights();
 if( ( pw.size() == std::size_t( N ) ) && ( pool.size() == pw.size() ) )
  f_weights.assign( pw.begin() , pw.end() );
 else
  f_weights.assign( N , N ? 1.0 / static_cast< double >( N ) : 0.0 );

 // pairwise ground costs ||xi_i - xi_j||_2^ell, ell = dss->get_ell(),
 // which an infinite component would make NaN
 const auto sz = dss->get_scenarioSize();
 for( int i = 0 ; i < N ; ++i )
  for( std::size_t d = 0 ; d < sz ; ++d )
   if( ! std::isfinite( dss->get_scenario_value( f_pool_map[ i ] , d ) ) )
    throw( std::invalid_argument(
     "CSSCScenarioReductionSolver::set_Block: component "
     + std::to_string( d ) + " of scenario "
     + std::to_string( f_pool_map[ i ] ) + " is not finite" ) );

 const double ell = dss->get_ell();
 f_dist.assign( N , std::vector< double >( N , 0.0 ) );
 for( int i = 0 ; i < N ; ++i )
  for( int j = 0 ; j < N ; ++j ) {
   double d2 = 0.0;
   for( std::size_t d = 0 ; d < sz ; ++d ) {
    double dd = dss->get_scenario_value( f_pool_map[ i ] , d )
              - dss->get_scenario_value( f_pool_map[ j ] , d );
    d2 += dd * dd;
    }
   f_dist[ i ][ j ] = ( ell == 1.0 ) ? std::sqrt( d2 )
                                     : std::pow( d2 , ell / 2 );
   }

 reduced_atoms.assign( N , false );
 ind_red.clear();
 if( f_K > 0 ) ind_red.reserve( static_cast< std::size_t >( f_K ) );
 f_solution_value = 0.0;
 }

/*--------------------------------------------------------------------------*/
/*--------------------------- set_ComputeConfig ----------------------------*/
/*--------------------------------------------------------------------------*/

void CSSCScenarioReductionSolver::set_ComputeConfig(
  const ComputeConfig * scfg )
{
 std::lock_guard< std::recursive_mutex > lock( f_mutex );

 Solver::set_ComputeConfig( scfg );

 if( ( ! scfg ) || ( ! scfg->f_extra_Configuration ) )
  return;

 auto bsc = dynamic_cast< BlockSolverConfig * >( scfg->f_extra_Configuration );
 if( ! bsc )
  throw( std::invalid_argument(
    "CSSCScenarioReductionSolver::set_ComputeConfig: the extra "
    "Configuration is not a BlockSolverConfig" ) );

 set_milp_config( bsc->clone() );
 }

/*--------------------------------------------------------------------------*/
/*-------------------------------- set_par ---------------------------------*/
/*--------------------------------------------------------------------------*/

void CSSCScenarioReductionSolver::set_par( idx_type par , int value )
{
 if( par == intFixWithMod ) {
  if( ( value < 0 ) || ( value > 1 ) )
   throw( std::invalid_argument( "CSSCScenarioReductionSolver::set_par: "
				 "intFixWithMod must be 0 or 1" ) );
  f_fix_with_mod = value;
  }
 else
  Solver::set_par( par , value );
 }

/*--------------------------------------------------------------------------*/

void CSSCScenarioReductionSolver::set_par( idx_type par , double value )
{
 if( par == dblMILPTimeLim )
  f_milp_time_limit = value;
 else
  Solver::set_par( par , value );
 }

/*--------------------------------------------------------------------------*/
/*-------------------------------- compute ---------------------------------*/
/*--------------------------------------------------------------------------*/

int CSSCScenarioReductionSolver::compute( bool /*changedvars*/ )
{
 std::lock_guard< std::recursive_mutex > lock( f_mutex );

 if( ! get_Block() ) return( kError );

 // the Block is only read here, hence it is read_lock()-ed for the whole
 // call, unless the identity of this Solver owns it already, and given back
 // however this ends; one that cannot be locked is reported by the return
 // value
 BlockLock lck( f_Block , f_id , true );
 if( ! lck )
  return( kBlockLocked );

 // K is set_nb_reduced(), or else that of the ScenarioReductionBlock
 f_Kc = f_K;
 if( f_Kc == 0 )
  if( auto srb = dynamic_cast< ScenarioReductionBlock * >( get_Block() ) )
   f_Kc = static_cast< int >( srb->get_nb_reduced() );

 if( f_Kc <= 0 || f_Kc > f_N )
  throw( std::logic_error(
   "CSSCScenarioReductionSolver::compute: K must be 0 < K <= N, by "
   "set_nb_reduced( K ) or ScenarioReductionBlock::set_nb_reduced( K )" ) );

 if( ! f_milp_config )
  throw( std::logic_error(
   "CSSCScenarioReductionSolver::compute: "
    "no BlockSolverConfig for the MILP, by set_milp_config() or by the "
    "extra Configuration of the ComputeConfig" ) );

 mod_clear();

 std::cout << "CSSC: reducing " << f_N << " -> " << f_Kc
           << " scenarios" << std::endl;

 if( ! compute_generic_V_matrix( f_V_matrix ) )
  return( kBlockLocked );
 solve_cssc_milp( f_V_matrix );

 return( kOK );
 }

/*--------------------------------------------------------------------------*/
/*------------------------- generic_var_extractor --------------------------*/
/*--------------------------------------------------------------------------*/
// Default VarExtractor: reads the here-and-now AbstractPaths straight from
// the TwoStageStochasticBlock and resolves them against \p block. Each path
// is a relative description ("go into nested Block #k, then Variable group
// X"), not tied to any particular live object, so the same list resolves
// correctly whether \p block is one of the TSSB's own scenario copies or a
// separate Block with the same structure (e.g. the live Block the solver
// reuses in Step 1). No knowledge of the concrete Block type is needed.
std::vector< ColVariable * >
CSSCScenarioReductionSolver::generic_var_extractor( Block * block ) const
{
 std::vector< ColVariable * > vars;
 if( ! f_tssb )
  return( vars );

 for( const auto & path : f_tssb->get_paths_to_static_here_and_now_vars() ) {
  const auto num = path->get_number_elements< ColVariable >( block );
  for( Index j = 0 ; j < num ; ++j )
   vars.push_back( path->get_element< ColVariable >( block , j ) );
  }

 return( vars );
 }

/*--------------------------------------------------------------------------*/
/*------------------------ compute_generic_V_matrix ------------------------*/
/*--------------------------------------------------------------------------*/

// Post-processing diagnostics for the V matrix: infeasible-pair count, a 4x4
// corner sample for a quick visual sanity check, and the max deviation from
// V[0][0] (near-zero deviation means every scenario has almost the same
// optimal cost, in which case CSSC has no real signal to cluster on and its
// choice of representatives is effectively arbitrary)
static void log_V_diagnostics( const std::vector< std::vector< double > > & V ,
                               int n )
{
 int inf_count = 0;
 for( int i = 0 ; i < n ; ++i )
  for( int j = 0 ; j < n ; ++j )
   if( V[ i ][ j ] < 0.0 ) ++inf_count;
 if( inf_count > 0 )
  std::cout << "  NOTE: " << inf_count
            << " off-diagonal LP(s) infeasible -> x_ij forced to 0 in MILP\n";

 double max_dev = 0.0;
 const double v00 = V[ 0 ][ 0 ];
 for( int i = 0 ; i < n ; ++i )
  for( int j = 0 ; j < n ; ++j )
   if( V[ i ][ j ] >= 0.0 )
    max_dev = std::max( max_dev , std::abs( V[ i ][ j ] - v00 ) );
 const int diag = std::min( n , 4 );
 std::cout << "  V matrix sample (first "
           << diag << "×" << diag << " corner):\n";
 for( int i = 0 ; i < diag ; ++i ) {
  for( int j = 0 ; j < diag ; ++j )
   if( V[ i ][ j ] < 0.0 )
    std::cout << std::setw( 14 ) << "INFEAS";
   else
    std::cout << std::setw( 14 ) << std::fixed << std::setprecision( 2 )
              << V[ i ][ j ];
  std::cout << "\n";
  }
 std::cout << "  max_deviation=" << max_dev
           << ( max_dev < 1.0 ? "  [FLAT: CSSC selects arbitrarily]"
                              : "  [has variation: CSSC meaningful]" )
           << "\n\n";

 int neg_count = 0;
 for( int j = 0 ; j < n ; ++j )
  for( int i = 0 ; i < n ; ++i )
   if( i != j && V[ j ][ i ] >= 0.0 &&
       V[ j ][ i ] - V[ j ][ j ] < -1e-6 )
    ++neg_count;
 }

// Build the N×N cost-space matrix V, where V[i][j] is the cost of applying the
// optimal first-stage solution of scenario i (y*_i) to scenario j's data.
// A single inner Block is generated once and reused for the whole loop, each
// scenario is loaded via incremental injection (StochasticBlock::set_data(),
// optionally followed by the registered DataInjector). The applicator, which
// is written all along, is lock()-ed by the identity of this Solver while it
// is written, and that identity is lent to the Solver attached to the inner
// Block, so that they find it owned rather than locked by someone else
bool CSSCScenarioReductionSolver::compute_generic_V_matrix(
				std::vector< std::vector< double > > & V )
{
 const int n = f_N;

 auto * srb = dynamic_cast< ScenarioReductionBlock * >( f_Block );
 auto * dss = dynamic_cast< DiscreteScenarioSet * >(
  srb->get_scenario_generator() );
 const auto scenario_size = dss->get_scenarioSize();

 V.assign( n , std::vector< double >( n , 0.0 ) );

 Block * inner = f_stoch_applicator->get_inner_block();
 std::vector< ColVariable * > fs_vars;
 {
  BlockLock lck( f_stoch_applicator , f_id );
  if( ! lck )
   return( false );

  inner->generate_abstract_variables();
  inner->generate_abstract_constraints();
  inner->generate_objective();

  // Identify here-and-now variables: the caller-provided extractor if set,
  // else the generic AbstractPath-based fallback. Called after
  // generate_abstract_variables() so pointers are stable
  fs_vars = f_var_extractor ? f_var_extractor( inner )
                            : generic_var_extractor( inner );
  }
 if( fs_vars.empty() )
  throw( std::runtime_error(
   "CSSCScenarioReductionSolver::compute_generic_V_matrix: "
   "VarExtractor returned no variables" ) );

 std::cout << "  Step 1: building " << n << "×" << n
           << " V matrix  (" << fs_vars.size()
           << " first-stage variables)..." << std::endl;

 // Attach solver once, stays for the entire V-matrix loop so that every
 // set_data() call propagates modifications to the solver correctly; the
 // Solver so attached are those that were not there before, and they are
 // detached however this method is left, after the applicator is given back
 // [see below], since detaching them may lock the inner Block
 const auto & rs = inner->get_registered_solvers();
 const std::vector< Solver * > before( rs.begin() , rs.end() );
 std::unique_ptr< BlockSolverConfig > sub_cfg(
  static_cast< BlockSolverConfig * >( f_milp_config->clone() ) );
 const auto detach = [ & ]() {
  sub_cfg->clear();
  sub_cfg->apply( inner );
  };

 std::vector< Solver * > attached;
 try {
  sub_cfg->apply( inner );
  for( auto s : rs )
   if( std::find( before.begin() , before.end() , s ) == before.end() )
    attached.push_back( s );
  }
 catch( ... ) {
  try { detach(); } catch( ... ) {}
  throw;
  }
 if( attached.empty() ) {
  detach();
  throw( std::runtime_error(
   "CSSCScenarioReductionSolver::compute_generic_V_matrix: "
   "failed to attach solver to inner block" ) );
  }
 Solver * sub_solver = attached.front();

 // the applicator is written from here to the end of the loop, hence it is
 // lock()-ed by the identity of this Solver, which is lent to the Solver
 // just attached; both are given back before the Solver are detached, also
 // when an exception leaves the loop
 BlockLock lck( f_stoch_applicator , f_id );
 if( ! lck ) {
  detach();
  return( false );
  }
 Solver::LentId lent;

 try {
  for( auto s : attached )
   lent.add( s , f_id );

  // Save original types, build continuous-relaxed types for the
  // off-diagonal LP. For kBinary(11) -> kPosUnitary(10): clear the integer
  // bit. This lets the solver treat fixed 0/1 vars as continuous bounds,
  // avoiding unnecessary MIP branching in the off-diagonal solves
  std::vector< ColVariable::var_type > orig_types( fs_vars.size() );
  std::vector< ColVariable::var_type > relax_types( fs_vars.size() );
  for( std::size_t k = 0 ; k < fs_vars.size() ; ++k ) {
   orig_types[ k ]  = fs_vars[ k ]->get_type();
   relax_types[ k ] = static_cast< ColVariable::var_type >(
    static_cast< int >( orig_types[ k ] ) & ~1 );
   }

  std::vector< double > y_star( fs_vars.size() );

  auto inject_scenario = [ & ]( const std::vector< double > & data ) {
   if( f_fix_with_mod ) {
    f_stoch_applicator->set_data( data , eNoBlck , eNoBlck );
    if( f_data_injector ) f_data_injector( inner , data );
    }
   else {
    f_stoch_applicator->set_data( data , eModBlck , eModBlck );
    inner->add_Modification( std::make_shared< NBModification >( inner ) );
    }
   };

  // Main an opportinity cost matrix (V-matrix) loop. For each row i:
  //   (a) solve scenario i on its own (diagonal V[i][i]), recording its
  //       optimal here-and-now solution y*_i;
  //   (b) fix the here-and-now variables at y*_i;
  //   (c) for every other scenario j, inject j's data and re-solve with
  //       y*_i fixed (off-diagonal V[i][j]), this measures how much
  //       scenario i's decision would cost if scenario j were the one that
  //       occurred;
  //   (d) unfix, ready for the next row
  for( int i = 0 ; i < n ; ++i ) {

   // (a) Inject scenario i and solve as MIP (original binary types).
   {
    std::vector< double > data( scenario_size );
    for( std::size_t d = 0 ; d < scenario_size ; ++d )
     data[ d ] = dss->get_scenario_value( f_pool_map[ i ] , d );
    inject_scenario( data );
    }

   {
    const int st = sub_solver->compute();
    if( st != Solver::kOK && st != Solver::kLowPrecision )
     throw( std::runtime_error(
      "CSSCScenarioReductionSolver::compute_generic_V_matrix: "
      "MIP diagonal solve failed (status=" + std::to_string( st ) +
      ") for scenario i=" + std::to_string( i ) ) );
    }
   sub_solver->get_var_solution();
   V[ i ][ i ] = sub_solver->get_var_value();

   // Save MIP-optimal first-stage values.
   for( std::size_t k = 0 ; k < fs_vars.size() ; ++k )
    y_star[ k ] = fs_vars[ k ]->get_value();

   // (b) Relax first-stage vars to continuous and fix them at y*_i.
   //     Relaxing binary->continuous lets us fix at a slightly-off-integer
   //     y*_i (MIP solver tolerance) without spurious infeasibility, and
   //     avoids branching on the fixed vars in the off-diagonal LP
   for( std::size_t k = 0 ; k < fs_vars.size() ; ++k )
    fs_vars[ k ]->set_type( relax_types[ k ] , eNoMod );
   for( std::size_t k = 0 ; k < fs_vars.size() ; ++k )
    fs_vars[ k ]->set_value( y_star[ k ] );
   for( auto * v : fs_vars )
    v->is_fixed( true , eModBlck );

   // (c) Off-diagonal: inject scenario j, solve with y* fixed.
   for( int j = 0 ; j < n ; ++j ) {
    if( j == i ) continue;
    std::vector< double > data_j( scenario_size );
    for( std::size_t d = 0 ; d < scenario_size ; ++d )
     data_j[ d ] = dss->get_scenario_value( f_pool_map[ j ] , d );
    inject_scenario( data_j );
    const int st = sub_solver->compute();
    if( st == Solver::kOK || st == Solver::kLowPrecision ) {
     sub_solver->get_var_solution();
     V[ i ][ j ] = sub_solver->get_var_value();
     }
     else {
     static std::atomic< int > first_inf_msg = 0;
     if( ++first_inf_msg <= 3 )
      std::cout << "    [DIAG] V[" << i << "][" << j
                << "] infeasible (status=" << st << ")\n";
     V[ i ][ j ] = -1.0;  // sentinel: x_ij forced to 0 in MILP
      }
    }

   // (d) Unfix and restore the original (binary) types for the next row's
   //     diagonal MIP. Type restore is silent (eNoMod), mirroring the
   //     silent relax in (b), the next row's inject_scenario() call is what
   //     makes the solver observe the restored types
   for( auto * v : fs_vars )
    v->is_fixed( false , eModBlck );
   for( std::size_t k = 0 ; k < fs_vars.size() ; ++k )
    fs_vars[ k ]->set_type( orig_types[ k ] , eNoMod );

   std::cout << "    row " << ( i + 1 ) << "/" << n
             << "  V[i][i]=" << std::fixed << std::setprecision( 2 )
             << V[ i ][ i ] << std::endl;
   }
  }
 catch( ... ) {
  lent.give_back();
  lck.unlock();
  try { detach(); } catch( ... ) {}
  throw;
  }

 lent.give_back();
 lck.unlock();
 detach();

 log_V_diagnostics( V , n );
 return( true );
 }

/*--------------------------------------------------------------------------*/
/*---------------------------- solve_cssc_milp -----------------------------*/
/*--------------------------------------------------------------------------*/
// CSSC MILP faithful to Keutchayan et al. (eq. 24-29).
// The absolute value is taken OUTSIDE the per-cluster sum (epigraph variables
// t_j), so deviations of opposite sign cancel within a cluster, the essential
// "mid-ground" property that lets CSSC group scenarios far apart in outcome
// space but close in cost space:
//
//   min  (1/N) * sum_j t_j                                    (eq. 24)
//   s.t. t_j >=  sum_{i: V[j][i]>=0} w_i (V[j,i]-V[j,j]) x_ij  (eq. 25)
//        t_j >= -sum_{i: V[j][i]>=0} w_i (V[j,i]-V[j,j]) x_ij  (eq. 26)
//        x_ij <= u_j,  x_jj = u_j    ∀i,j                      (eq. 27)
//        sum_j x_ij = 1,  sum_j u_j = K                        (eq. 28)
//        x_ij, u_j ∈ {0,1},  t_j >= 0 continuous               (eq. 29)
//        x_ij = 0  for infeasible pairs (V[j][i] < 0)
//
// with w_i = N p_i, p_i the probabilities of the pool (1 if uniform)

void CSSCScenarioReductionSolver::solve_cssc_milp(
 const std::vector< std::vector< double > > & V )
{
 const int n = f_N;
 const int K = f_Kc;

 std::cout << "  Step 2: MILP partitioning (N=" << n << ", K=" << K
           << ")..." << std::endl;

 // an AbstractBlock deletes only the containers it is told how to dispose
 // of [see BaseGroup::set_storage_deleter()], which own() does, and not the
 // Objective given to it, which is declared before it so as to outlive it
 std::unique_ptr< FRealObjective > milp_obj;
 auto milp_block = std::make_unique< AbstractBlock >();
 const auto own = []( const Vec_Group & groups , auto * c ) {
  groups.back()->set_storage_deleter( [ c ]( void ) { delete c; } );
  };

 auto * x_vars_p = new std::vector< ColVariable >( n * n );
 auto * u_vars_p = new std::vector< ColVariable >( n );
 // per-cluster absolute-value epigraph variables
 auto * t_vars_p = new std::vector< ColVariable >( n );
 auto & x_vars   = *x_vars_p;
 auto & u_vars   = *u_vars_p;
 auto & t_vars   = *t_vars_p;

 for( int i = 0 ; i < n * n ; ++i )
  x_vars[ i ].set_type( ColVariable::kBinary );
 for( int j = 0 ; j < n ; ++j )
  u_vars[ j ].set_type( ColVariable::kBinary );
 // t_j are continuous and >= 0 (enforced implicitly by t_j >= +-sum below)
 for( int j = 0 ; j < n ; ++j )
  t_vars[ j ].set_type( ColVariable::kContinuous );

 milp_block->add_static_variable( x_vars );
 own( milp_block->get_static_variable_groups() , x_vars_p );
 milp_block->add_static_variable( u_vars );
 own( milp_block->get_static_variable_groups() , u_vars_p );
 milp_block->add_static_variable( t_vars );
 own( milp_block->get_static_variable_groups() , t_vars_p );

 // Fix x_ij = 0 for infeasible pairs (V[j][i] < 0 sentinel).
 {
  int inf_pairs = 0;
  for( int j = 0 ; j < n ; ++j )
   for( int i = 0 ; i < n ; ++i )
    if( i != j && V[ j ][ i ] < 0.0 ) {
     LinearFunction::v_coeff_pair terms;
     terms.emplace_back( &x_vars[ i * n + j ] , 1.0 );
     auto lf  = std::make_unique< LinearFunction >( std::move( terms ) );
     auto con = std::make_unique< FRowConstraint >();
     con->set_lhs( -Inf< double >() );
     con->set_rhs( 0.0 );
     con->set_function( lf.release() , eNoMod );
     auto c = con.release();
     milp_block->add_static_constraint( *c );
     own( milp_block->get_static_constraint_groups() , c );
     ++inf_pairs;
     }
  if( inf_pairs > 0 )
   std::cout << "  Fixing " << inf_pairs << " infeasible x_ij = 0\n";
  }

 // x_ij <= u_j  (eq. 27a)
 for( int i = 0 ; i < n ; ++i )
  for( int j = 0 ; j < n ; ++j ) {
   LinearFunction::v_coeff_pair terms;
   terms.emplace_back( &x_vars[ i * n + j ] ,  1.0 );
   terms.emplace_back( &u_vars[ j ]         , -1.0 );
   auto lf  = std::make_unique< LinearFunction >( std::move( terms ) );
   auto con = std::make_unique< FRowConstraint >();
   con->set_lhs( -Inf< double >() );
   con->set_rhs( 0.0 );
   con->set_function( lf.release() , eNoMod );
   auto c = con.release();
   milp_block->add_static_constraint( *c );
   own( milp_block->get_static_constraint_groups() , c );
   }

 // x_jj = u_j  (eq. 27b)
 for( int j = 0 ; j < n ; ++j ) {
  LinearFunction::v_coeff_pair terms;
  terms.emplace_back( &x_vars[ j * n + j ] ,  1.0 );
  terms.emplace_back( &u_vars[ j ]         , -1.0 );
  auto lf  = std::make_unique< LinearFunction >( std::move( terms ) );
  auto con = std::make_unique< FRowConstraint >();
  con->set_lhs( 0.0 );
  con->set_rhs( 0.0 );
  con->set_function( lf.release() , eNoMod );
  auto c = con.release();
  milp_block->add_static_constraint( *c );
  own( milp_block->get_static_constraint_groups() , c );
  }

 // sum_j x_ij = 1  (eq. 28a)
 for( int i = 0 ; i < n ; ++i ) {
  LinearFunction::v_coeff_pair terms;
  for( int j = 0 ; j < n ; ++j )
   terms.emplace_back( &x_vars[ i * n + j ] , 1.0 );
  auto lf  = std::make_unique< LinearFunction >( std::move( terms ) );
  auto con = std::make_unique< FRowConstraint >();
  con->set_lhs( 1.0 );
  con->set_rhs( 1.0 );
  con->set_function( lf.release() , eNoMod );
  auto c = con.release();
  milp_block->add_static_constraint( *c );
  own( milp_block->get_static_constraint_groups() , c );
  }

 // sum_j u_j = K  (eq. 28b)
 {
  LinearFunction::v_coeff_pair terms;
  for( int j = 0 ; j < n ; ++j )
   terms.emplace_back( &u_vars[ j ] , 1.0 );
  auto lf  = std::make_unique< LinearFunction >( std::move( terms ) );
  auto con = std::make_unique< FRowConstraint >();
  con->set_lhs( static_cast< double >( K ) );
  con->set_rhs( static_cast< double >( K ) );
  con->set_function( lf.release() , eNoMod );
  auto c = con.release();
  milp_block->add_static_constraint( *c );
  own( milp_block->get_static_constraint_groups() , c );
  }

 // Absolute-value linearization (Keutchayan et al. eq. 25-26).  For each
 // candidate representative j let
 //     S_j = sum_{i: feasible} N p_i (V[j][i] - V[j][j]) * x_ij
 // be the *signed* clustering discrepancy of cluster j (the goodness of fit:
 // how well representative j's cost reproduces the aggregate cost of its
 // members, note the absolute value is taken outside the sum, so members
 // whose deviations have opposite signs cancel, which is the essential
 // "mid-ground" property of CSSC).  We model t_j >= |S_j| with two rows:
 //     t_j - S_j >= 0      (t_j >=  S_j)
 //     t_j + S_j >= 0      (t_j >= -S_j)
 // Infeasible pairs (V[j][i] < 0) are excluded from S_j (their x_ij is 0)
 for( int j = 0 ; j < n ; ++j ) {
  // t_j - S_j >= 0
  LinearFunction::v_coeff_pair pos;
  pos.emplace_back( &t_vars[ j ] , 1.0 );
  for( int i = 0 ; i < n ; ++i ) {
   if( V[ j ][ i ] < 0.0 ) continue;
   const double c = ( V[ j ][ i ] - V[ j ][ j ] ) * n * f_weights[ i ];
   if( std::abs( c ) > 1e-15 )
    pos.emplace_back( &x_vars[ i * n + j ] , -c );
   }
  {
   auto lf  = std::make_unique< LinearFunction >( std::move( pos ) );
   auto con = std::make_unique< FRowConstraint >();
   con->set_lhs( 0.0 );
   con->set_rhs( Inf< double >() );
   con->set_function( lf.release() , eNoMod );
   auto c = con.release();
   milp_block->add_static_constraint( *c );
   own( milp_block->get_static_constraint_groups() , c );
   }
  // t_j + S_j >= 0
  LinearFunction::v_coeff_pair neg;
  neg.emplace_back( &t_vars[ j ] , 1.0 );
  for( int i = 0 ; i < n ; ++i ) {
   if( V[ j ][ i ] < 0.0 ) continue;
   const double c = ( V[ j ][ i ] - V[ j ][ j ] ) * n * f_weights[ i ];
   if( std::abs( c ) > 1e-15 )
    neg.emplace_back( &x_vars[ i * n + j ] , c );
   }
  {
   auto lf  = std::make_unique< LinearFunction >( std::move( neg ) );
   auto con = std::make_unique< FRowConstraint >();
   con->set_lhs( 0.0 );
   con->set_rhs( Inf< double >() );
   con->set_function( lf.release() , eNoMod );
   auto c = con.release();
   milp_block->add_static_constraint( *c );
   own( milp_block->get_static_constraint_groups() , c );
   }
  }

 // Objective: min (1/N) * sum_j t_j   (Keutchayan et al. eq. 24)
 {
  const double inv_n = 1.0 / static_cast< double >( n );
  LinearFunction::v_coeff_pair terms;
  for( int j = 0 ; j < n ; ++j )
   terms.emplace_back( &t_vars[ j ] , inv_n );
  auto lf  = std::make_unique< LinearFunction >( std::move( terms ) );
  milp_obj = std::make_unique< FRealObjective >( milp_block.get() ,
                                                  lf.release() );
  milp_obj->set_sense( Objective::eMin );
  milp_block->set_objective( milp_obj.get() );
  }

 milp_block->generate_abstract_variables();

 auto * milp_cfg =
   static_cast< BlockSolverConfig * >( f_milp_config->clone() );
 milp_cfg->apply( milp_block.get() );

 Solver * milp_solver = milp_block->get_registered_solvers().empty()
  ? nullptr : milp_block->get_registered_solvers().front();
 if( ! milp_solver ) {
  milp_cfg->clear();
  milp_cfg->apply( milp_block.get() );
  delete milp_cfg;
  throw( std::runtime_error(
   "CSSCScenarioReductionSolver::solve_cssc_milp: no solver attached" ) );
  }

 // Bound the abs-of-sum MILP so a weak LP relaxation cannot make it hang;
 // on time-out we accept the best incumbent found (a valid clustering)
 if( f_milp_time_limit > 0.0 )
  milp_solver->set_par( Solver::dblMaxTime , f_milp_time_limit );

 const int status = milp_solver->compute();
 const bool have_feasible =
  ( status == Solver::kOK ) || ( status == Solver::kLowPrecision ) ||
  ( ( status == Solver::kStopTime || status == Solver::kStopIter ) &&
    milp_solver->get_var_value() < Inf< double >() );
 if( ! have_feasible ) {
  milp_cfg->clear();
  milp_cfg->apply( milp_block.get() );
  delete milp_cfg;
  throw( std::runtime_error(
   "CSSCScenarioReductionSolver::solve_cssc_milp: MILP failed (status "
   + std::to_string( status ) + ")" ) );
  }
 if( status == Solver::kStopTime || status == Solver::kStopIter )
  std::cout << "  [WARN] Step-2 MILP hit its limit (status=" << status
            << "); using best incumbent (clustering valid, optimality not "
               "proven). Raise set_milp_time_limit() for a tighter "
               "solution.\n";

 milp_solver->get_var_solution();
 const double cssc_obj = milp_solver->get_var_value();
 milp_cfg->clear();
 milp_cfg->apply( milp_block.get() );
 delete milp_cfg;

 std::cout << "  CSSC discrepancy (MILP obj) = "
           << std::fixed << std::setprecision( 4 ) << cssc_obj << std::endl;

 // Extract representatives (u_j = 1)
 ind_red.clear();
 f_representatives.clear();
 for( int j = 0 ; j < n ; ++j )
  if( u_vars[ j ].get_value() > 0.5 )
   ind_red.push_back( static_cast< Index >( j ) );
 f_representatives = ind_red;

 // Fallback: if MILP solution is fractional, take K highest u_j values
 if( static_cast< int >( ind_red.size() ) != K ) {
  std::vector< int > all( n );
  std::iota( all.begin() , all.end() , 0 );
  std::sort( all.begin() , all.end() , [ & ]( int a , int b ) {
   return( u_vars[ a ].get_value() > u_vars[ b ].get_value() );
   } );
  ind_red.clear();
  for( int k = 0 ; k < K ; ++k )
   ind_red.push_back( static_cast< Index >( all[ k ] ) );
  std::sort( ind_red.begin() , ind_red.end() );
  f_representatives = ind_red;
  }

 // Assignments: x_ij = 1 -> scenario i assigned to representative j
 f_assignments.assign( n , ind_red[ 0 ] );
 for( int i = 0 ; i < n ; ++i )
  for( int j = 0 ; j < n ; ++j )
   if( x_vars[ i * n + j ].get_value() > 0.5 ) {
    f_assignments[ i ] = static_cast< Index >( j );
    break;
    }

 std::unordered_set< Index > rep_set( ind_red.begin() , ind_red.end() );
 indices_to_choose.clear();
 for( int i = 0 ; i < n ; ++i )
  if( ! rep_set.count( static_cast< Index >( i ) ) )
   indices_to_choose.push_back( static_cast< Index >( i ) );

 update_reduced_atoms();

 // ell-th power of the ell-Wasserstein distance to the best distribution
 // supported on the representatives
 double wasserstein = 0.0;
 for( int i = 0 ; i < n ; ++i ) {
  double min_d = std::numeric_limits< double >::infinity();
  for( auto r : ind_red )
   min_d = std::min( min_d , f_dist[ i ][ r ] );
  wasserstein += f_weights[ i ] * min_d;
  }
 f_solution_value = wasserstein;

 }

/*--------------------------------------------------------------------------*/
/*---------------------------- get_var_solution ----------------------------*/
/*--------------------------------------------------------------------------*/

void CSSCScenarioReductionSolver::get_var_solution( Configuration * /*solc*/ )
{
 std::lock_guard< std::recursive_mutex > lock( f_mutex );

 if( ! f_Block )
  throw( std::logic_error(
   "CSSCScenarioReductionSolver::get_var_solution: no Block set" ) );

 auto * srb = dynamic_cast< ScenarioReductionBlock * >( f_Block );
 if( ! srb )
  throw( std::logic_error(
   "CSSCScenarioReductionSolver::get_var_solution: not a SRB" ) );

 ScenarioReductionBlockSolution sol;
 sol.selected_indices.reserve( f_representatives.size() );
 for( auto r : f_representatives )
  sol.selected_indices.push_back( f_pool_map[ r ] );

 sol.assignments.resize( static_cast< std::size_t >( f_N ) );
 for( int i = 0 ; i < f_N ; ++i )
  sol.assignments[ i ] = f_pool_map[ f_assignments[ i ] ];

 sol.weights.resize( f_representatives.size() , 0.0 );
 for( int i = 0 ; i < f_N ; ++i ) {
  const Index rep_abs = sol.assignments[ i ];
  auto it = std::find( sol.selected_indices.begin() ,
                       sol.selected_indices.end() , rep_abs );
  if( it != sol.selected_indices.end() ) {
   const std::size_t pos =
    std::distance( sol.selected_indices.begin() , it );
   sol.weights[ pos ] += f_weights[ i ];
   }
  }

 srb->set_solution( sol );
 }

/*--------------------------------------------------------------------------*/
/*---------------- End File CSSCScenarioReductionSolver.cpp ----------------*/
/*--------------------------------------------------------------------------*/
