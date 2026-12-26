/*--------------------------------------------------------------------------*/
/*--------------------------- File unit_test.cpp ---------------------------*/
/*--------------------------------------------------------------------------*/
/** @file
 * Unit test of the heuristics of ScenarioReductionSolver (baseline,
 * Dupacova, best-fit and first-fit) on small synthetic DiscreteScenarioSet,
 * whose optimal reduction is known by construction, so that what is checked
 * is the value and not only the shape of the result. It needs nothing but
 * the module and its dependencies: the ScenarioReductionBlock the Solver is
 * attached to comes from StochasticBlock, and the DiscreteScenarioSet is
 * filled in memory.
 *
 * The cases are the edge ones of a reduction of N scenarios to K:
 *
 * - K = N, where every scenario represents itself and the Wasserstein
 *   distance is 0;
 *
 * - K = 1, where Dupacova and the two local searches have to find the
 *   medoid of the set, and the only representative takes all the mass;
 *
 * - identical scenarios, where the distance is 0 whatever is picked and
 *   the K representatives still have to be K distinct indices;
 *
 * - non-uniform weights, where the baseline has to pick the K scenarios
 *   of highest weight and the aggregated weight of a representative is the
 *   sum of those of the scenarios assigned to it;
 *
 * - the invalid K (0 and N + 1), which compute() refuses;
 * - a scenario with an infinite component, which set_Block() refuses, the
 *   distance to it being infinite or NaN;
 *
 * - the lock of the ScenarioReductionBlock in compute(), which waits for a
 *   lock of another thread, returns kBlockLocked under one of another
 *   owner in its thread, goes on under one of its identity (as lent to
 *   it), and gives the Block back;
 *
 * - the lock of the ScenarioReductionBlock in
 *   CSSCScenarioReductionSolver::compute(), which returns kBlockLocked
 *   under one of another owner in its thread, and gives the Block back
 *   also when it throws;
 *
 * - the lock of the scenario applicator in
 *   CSSCScenarioReductionSolver::compute(), with the ProbeSolver of
 *   InnerBSCfg-probe.txt on its inner Block: the applicator is owned by the
 *   identity of the CSSC while its data are written and while the Solver
 *   of a scenario runs, that Solver locks the inner Block under the
 *   identity lent to it, kBlockLocked is returned under a lock of another
 *   owner, and when the Solver of a scenario fails the applicator is given
 *   back, the identity taken back and the Solver detached;
 *
 * - DiscreteScenarioSet::init_representative_pool() with the Solver of the
 *   BlockSolverConfig of SRBSCfg-dupacova.txt, i.e., of a file, which reads
 *   K from the ScenarioReductionBlock: the representatives and their
 *   aggregated weights are those of the Solver, a second call with the same
 *   K gives them back, one with another K reduces the whole set again, and
 *   INFScenario gives back the whole set with its weights; with
 *   SRBSCfg-baseline.txt the method is that of intAlgorithm in the file.
 *
 * \author Donato Meoli \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 *
 * \copyright &copy; by Donato Meoli
 */
/*--------------------------------------------------------------------------*/
/*------------------------------ INCLUDES ----------------------------------*/
/*--------------------------------------------------------------------------*/

#include "AbstractBlock.h"
#include "BlockSolverConfig.h"
#include "CSSCScenarioReductionSolver.h"
#include "DiscreteScenarioSet.h"
#include "ScenarioReductionBlock.h"
#include "ScenarioReductionSolver.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <latch>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

/*--------------------------------------------------------------------------*/

using namespace SMSpp_di_unipi_it;

using Algorithm = ScenarioReductionSolver::Algorithm;
using Index = ScenarioGenerator::ScenarioIndex;
using Scenarios = std::vector< std::vector< double > >;

/*--------------------------------------------------------------------------*/

static int failures = 0;

static void check( bool cond , const std::string & what )
{
 std::cout << ( cond ? "  ok   " : "  FAIL " ) << what << std::endl;
 if( ! cond )
  ++failures;
 }

static void check_eq( double a , double b , const std::string & what )
{
 check( std::abs( a - b ) <= 1e-9 , what + " (got " + std::to_string( a ) +
        ", want " + std::to_string( b ) + ")" );
 }

/*--------------------------------------------------------------------------*/
/*--------------------------- CLASS ProbeSolver ----------------------------*/
/*--------------------------------------------------------------------------*/
/// a Solver that solves nothing and records how the applicator is locked
/** Each compute() locks the Block under the identity of the Solver, as a
 * :MILPSolver does, and records whether the scenario applicator is owned by
 * that identity; the fail_at-th call returns kError. */

class ProbeSolver : public Solver
{
 public:

 static Block * applicator;  ///< the Block that has to be owned
 static int calls;           ///< how many compute() so far
 static int fail_at;         ///< the compute() returning kError, 0 = none
 static bool owned;          ///< the applicator owned by every compute()

 int compute( bool changedvars = true ) override {
  ++calls;
  BlockLock lck( f_Block , id() );
  owned = owned && bool( lck ) && applicator->is_owned_by( id() );
  return( calls == fail_at ? kError : kOK );
  }

 void get_var_solution( Configuration * solc = nullptr ) override {}

 SMSpp_insert_in_factory_h;

 };  // end( class( ProbeSolver ) )

Block * ProbeSolver::applicator = nullptr;
int ProbeSolver::calls = 0;
int ProbeSolver::fail_at = 0;
bool ProbeSolver::owned = true;

SMSpp_insert_in_factory_cpp_0( ProbeSolver );

/*--------------------------------------------------------------------------*/

static const std::vector< std::pair< Algorithm , std::string > > algorithms = {
 { Algorithm::Baseline , "baseline" } ,
 { Algorithm::Dupacova , "dupacova" } ,
 { Algorithm::BestFit  , "bestfit"  } ,
 { Algorithm::FirstFit , "firstfit" } };

/*--------------------------------------------------------------------------*/
// a DiscreteScenarioSet filled in memory, its pool being the whole set

static std::unique_ptr< DiscreteScenarioSet > make_dss(
 const Scenarios & scenarios , const std::vector< double > & weights = {} )
{
 auto dss = std::make_unique< DiscreteScenarioSet >();
 dss->load_from_memory( scenarios , weights );
 dss->init_representative_pool();
 return( dss );
 }

/*--------------------------------------------------------------------------*/
// what a reduction returns: the solution the Solver writes in the Block and
// the Wasserstein distance it reports

struct Reduction {
 ScenarioReductionBlockSolution sol;
 double value;
 };

static Reduction reduce( DiscreteScenarioSet * dss , int K , Algorithm a )
{
 ScenarioReductionBlock srb;
 srb.set_scenario_generator( dss );

 ScenarioReductionSolver srs;
 srs.set_nb_reduced( K );
 srs.set_algorithm( a );
 srs.set_Block( &srb );

 const int status = srs.compute();
 if( status != Solver::kOK )
  throw( std::runtime_error( "compute() returned " +
                             std::to_string( status ) ) );
 srs.get_var_solution();

 Reduction r{ srb.get_solution() , srs.get_var_value() };
 srs.set_Block( nullptr );
 return( r );
 }

/*--------------------------------------------------------------------------*/
// the properties every reduction of N scenarios to K has to have: K distinct
// representatives among the N, every scenario assigned to one of them, and
// aggregated weights that sum to 1, each being the sum of the weights of the
// scenarios assigned to that representative

static void check_valid( const Reduction & r ,
                         const std::vector< double > & w ,
                         std::size_t K , const std::string & tag )
{
 const auto N = w.size();
 const auto & s = r.sol;

 check( s.selected_indices.size() == K , tag + ": K representatives" );
 const std::set< Index > sel( s.selected_indices.begin() ,
                              s.selected_indices.end() );
 check( sel.size() == s.selected_indices.size() ,
        tag + ": the representatives are distinct" );
 check( std::all_of( sel.begin() , sel.end() ,
                     [ N ]( Index i ) { return( i < N ); } ) ,
        tag + ": the representatives are scenarios of the set" );

 check( s.assignments.size() == N , tag + ": one assignment per scenario" );
 bool assigned = s.assignments.size() == N;
 for( std::size_t i = 0 ; assigned && i < N ; ++i )
  assigned = sel.count( s.assignments[ i ] ) > 0;
 check( assigned , tag + ": every scenario goes to a representative" );

 check( s.weights.size() == s.selected_indices.size() ,
        tag + ": one weight per representative" );
 if( ! assigned || s.weights.size() != s.selected_indices.size() )
  return;

 double sum = 0;
 bool aggregated = true;
 for( std::size_t k = 0 ; k < s.selected_indices.size() ; ++k ) {
  double mass = 0;
  for( std::size_t i = 0 ; i < N ; ++i )
   if( s.assignments[ i ] == s.selected_indices[ k ] )
    mass += w[ i ];
  aggregated = aggregated && std::abs( mass - s.weights[ k ] ) <= 1e-9;
  sum += s.weights[ k ];
  }
 check_eq( sum , 1 , tag + ": the weights sum to 1" );
 check( aggregated , tag + ": the weight of a representative is the mass "
                           "of its scenarios" );
 }

/*--------------------------------------------------------------------------*/
// K = N: nothing is reduced

static void test_K_equals_N( void )
{
 std::cout << "K = N" << std::endl;
 const Scenarios sc = { { 0 , 0 } , { 1 , 0 } , { 0 , 2 } , { 3 , 3 } ,
                        { 5 , 1 } , { 2 , 7 } };
 const std::vector< double > w( sc.size() , 1.0 / sc.size() );

 for( const auto & [ a , name ] : algorithms ) {
  auto dss = make_dss( sc );
  const auto r = reduce( dss.get() , sc.size() , a );
  check_valid( r , w , sc.size() , name );
  bool self = r.sol.assignments.size() == sc.size();
  for( Index i = 0 ; self && i < sc.size() ; ++i )
   self = r.sol.assignments[ i ] == i;
  check( self , name + ": every scenario represents itself" );
  check_eq( r.value , 0 , name + ": the distance is 0" );
  }
 }

/*--------------------------------------------------------------------------*/
// K = 1: the representative is the medoid, i.e., the scenario minimising the
// sum of the distances to all the others, here the third of the points 0, 1,
// 2, 3 and 10 of the line, at distance 12 / 5 on average

static void test_K_equals_1( void )
{
 std::cout << "K = 1" << std::endl;
 const Scenarios sc = { { 0 } , { 1 } , { 2 } , { 3 } , { 10 } };
 const std::vector< double > w( sc.size() , 1.0 / sc.size() );

 for( const auto & [ a , name ] : algorithms ) {
  auto dss = make_dss( sc );
  const auto r = reduce( dss.get() , 1 , a );
  check_valid( r , w , 1 , name );
  if( r.sol.weights.size() == 1 )
   check_eq( r.sol.weights[ 0 ] , 1 , name + ": the representative takes "
                                             "all the mass" );
  if( a == Algorithm::Baseline )
   continue;  // the K heaviest scenarios, which with equal weights is any
  check( r.sol.selected_indices.size() == 1 &&
         r.sol.selected_indices[ 0 ] == 2 , name + ": the medoid is chosen" );
  check_eq( r.value , 12.0 / 5 , name + ": the distance of the medoid" );
  }
 }

/*--------------------------------------------------------------------------*/
// identical scenarios: every choice is optimal, but it is still a choice of
// K distinct scenarios

static void test_identical_scenarios( void )
{
 std::cout << "identical scenarios" << std::endl;
 const Scenarios sc( 5 , std::vector< double >{ 4 , -1 , 2 } );
 const std::vector< double > w( sc.size() , 1.0 / sc.size() );

 for( const auto & [ a , name ] : algorithms )
  for( int K : { 1 , 2 , 5 } ) {
   auto dss = make_dss( sc );
   const auto tag = name + " K = " + std::to_string( K );
   const auto r = reduce( dss.get() , K , a );
   check_valid( r , w , K , tag );
   check_eq( r.value , 0 , tag + ": the distance is 0" );
   }
 }

/*--------------------------------------------------------------------------*/
// non-uniform weights: two clusters of three points each, the one around 0
// carrying 0.8 of the mass and the one around 10 the remaining 0.2, and
// inside the first one the heaviest point at 0

static void test_nonuniform_weights( void )
{
 std::cout << "non-uniform weights" << std::endl;
 const Scenarios sc = { { 10 } , { 0 } , { 11 } , { 1 } , { 12 } , { -1 } };
 const std::vector< double > w = { 0.05 , 0.5 , 0.1 , 0.15 , 0.05 , 0.15 };

 for( const auto & [ a , name ] : algorithms ) {
  auto dss = make_dss( sc , w );
  const auto r = reduce( dss.get() , 2 , a );
  check_valid( r , w , 2 , name );
  std::set< Index > sel( r.sol.selected_indices.begin() ,
                         r.sol.selected_indices.end() );
  if( a == Algorithm::Baseline ) {
   // the two heaviest, 0 (weight 0.5) and either of 1 and -1 (0.15)
   check( sel.count( 1 ) && ( sel.count( 3 ) || sel.count( 5 ) ) ,
          name + ": the two heaviest scenarios are chosen" );
   continue;
   }
  // one representative per cluster: 0 for the first one, where it is the
  // weighted medoid, and 11 for the second one, where it is the medoid;
  // the distance is then 0.15 + 0.15 + 0.05 + 0.05 = 0.4
  check( sel == std::set< Index >{ 1 , 2 } ,
         name + ": the weighted medoid of each cluster is chosen" );
  check_eq( r.value , 0.4 , name + ": the weighted distance" );
  }
 }

/*--------------------------------------------------------------------------*/
// K out of ( 0 , N ] is refused

static void test_invalid_K( void )
{
 std::cout << "invalid K" << std::endl;
 const Scenarios sc = { { 0 } , { 1 } , { 2 } };

 for( const auto & [ a , name ] : algorithms )
  for( int K : { 0 , 4 } ) {
   auto dss = make_dss( sc );
   ScenarioReductionBlock srb;
   srb.set_scenario_generator( dss.get() );
   ScenarioReductionSolver srs;
   srs.set_nb_reduced( K );
   srs.set_algorithm( a );
   srs.set_Block( &srb );
   bool thrown = false;
   try { srs.compute(); }
   catch( const std::logic_error & ) { thrown = true; }
   check( thrown , name + ": K = " + std::to_string( K ) + " is refused" );
   srs.set_Block( nullptr );
   }
 }

/*--------------------------------------------------------------------------*/
// a scenario with a component that is not finite is refused by set_Block(),
// both when it is the only one, which makes the distances to it infinite,
// and when two are, which makes the distance between them NaN

static void test_nonfinite_scenario( void )
{
 std::cout << "non-finite scenario" << std::endl;
 const double inf = std::numeric_limits< double >::infinity();
 const std::vector< Scenarios > cases = {
  { { 0 , 1 } , { inf , 1 } , { 2 , 1 } } ,
  { { 0 , inf } , { 1 , inf } , { 2 , 0 } } };

 for( const auto & sc : cases ) {
  auto dss = make_dss( sc );
  ScenarioReductionBlock srb;
  srb.set_scenario_generator( dss.get() );
  ScenarioReductionSolver srs;
  srs.set_nb_reduced( 2 );
  bool thrown = false;
  try { srs.set_Block( &srb ); }
  catch( const std::invalid_argument & ) { thrown = true; }
  check( thrown , "a scenario with an infinite component is refused" );
  srs.set_Block( nullptr );
  }
 }

/*--------------------------------------------------------------------------*/
// the lock of the ScenarioReductionBlock in compute()

static void test_lock( void )
{
 std::cout << "lock" << std::endl;
 const Scenarios sc = { { 0 } , { 1 } , { 2 } };
 auto dss = make_dss( sc );
 ScenarioReductionBlock srb;
 srb.set_scenario_generator( dss.get() );
 ScenarioReductionSolver srs;
 srs.set_nb_reduced( 2 );
 srs.set_Block( &srb );
 int other = 0;  // the identity of another owner

 // a lock of another thread: compute() waits until it is given back
 {
  std::latch held( 1 );
  std::latch release( 1 );
  std::atomic< bool > done = false;
  bool locked = false;
  int st = Solver::kUnEval;
  std::thread holder( [ & ]() {
   locked = srb.lock( & other );
   held.count_down();
   release.wait();
   if( locked )
    srb.unlock( & other );
   } );
  held.wait();
  std::thread solver( [ & ]() {
   st = srs.compute();
   done = true;
   } );
  std::this_thread::sleep_for( std::chrono::milliseconds( 100 ) );
  const bool waited = ! done;
  release.count_down();
  holder.join();
  solver.join();
  check( locked && waited && ( st == Solver::kOK ) ,
         "compute() waits for the lock of another thread" );
  }

 // a lock of another owner in this thread
 check( srb.lock( & other ) , "the Block locked by another owner" );
 check( srs.compute() == Solver::kBlockLocked ,
        "kBlockLocked under the lock of another owner" );
 srb.unlock( & other );

 // a lock of the identity of the Solver, as lent to it
 check( srb.lock( srs.id() ) , "the Block locked by the identity" );
 check( ( srs.compute() == Solver::kOK ) && srb.is_owned_by( srs.id() ) ,
        "compute() goes on under its identity" );
 srb.unlock( srs.id() );

 // the Block is free after compute()
 const bool free = srb.lock( & other );
 check( free , "the Block given back" );
 if( free )
  srb.unlock( & other );
 srs.set_Block( nullptr );
 }

/*--------------------------------------------------------------------------*/
// the lock of the ScenarioReductionBlock in
// CSSCScenarioReductionSolver::compute()

static void test_cssc_lock( void )
{
 std::cout << "CSSC lock" << std::endl;
 const Scenarios sc = { { 0 } , { 1 } , { 2 } };
 auto dss = make_dss( sc );
 TwoStageStochasticBlock tssb;
 StochasticBlock stoch;
 ScenarioReductionBlock srb;
 srb.set_scenario_generator( dss.get() );
 srb.set_stochastic_block( &tssb );
 srb.set_scenario_applicator( &stoch );
 CSSCScenarioReductionSolver cssc;
 cssc.set_nb_reduced( 2 );
 cssc.set_Block( &srb );
 int other = 0;  // the identity of another owner

 // a lock of another owner in this thread
 check( srb.lock( & other ) , "the Block locked by another owner" );
 check( cssc.compute() == Solver::kBlockLocked ,
        "kBlockLocked under the lock of another owner" );
 srb.unlock( & other );

 // the Block free: compute() takes it, throws for want of
 // set_milp_config() and gives it back
 bool thrown = false;
 try { cssc.compute(); }
 catch( const std::logic_error & ) { thrown = true; }
 check( thrown , "compute() throws with no set_milp_config()" );
 const bool free = srb.lock( & other );
 check( free , "the Block given back" );
 if( free )
  srb.unlock( & other );
 cssc.set_Block( nullptr );
 }

/*--------------------------------------------------------------------------*/
// the lock of the scenario applicator in
// CSSCScenarioReductionSolver::compute(): 3 scenarios, the second row of the
// V matrix failing at its diagonal, i.e., at the 4th solve

static void test_cssc_applicator_lock( void )
{
 std::cout << "CSSC applicator lock" << std::endl;
 const Scenarios sc = { { 0 } , { 1 } , { 2 } };
 auto dss = make_dss( sc );
 ColVariable x;
 auto inner = new AbstractBlock;
 inner->add_static_variable( x , "x" );
 TwoStageStochasticBlock tssb;
 StochasticBlock stoch;
 stoch.set_inner_block( inner );
 ScenarioReductionBlock srb;
 srb.set_scenario_generator( dss.get() );
 srb.set_stochastic_block( &tssb );
 srb.set_scenario_applicator( &stoch );

 auto c = Configuration::deserialize( "InnerBSCfg-probe.txt" );
 auto bsc = dynamic_cast< BlockSolverConfig * >( c );
 if( ! bsc ) {
  delete c;
  throw( std::invalid_argument(
		     "InnerBSCfg-probe.txt is not a BlockSolverConfig" ) );
  }

 CSSCScenarioReductionSolver cssc;
 cssc.set_milp_config( bsc );
 cssc.set_nb_reduced( 2 );
 cssc.set_var_extractor( [ & ]( Block * ) {
  return( std::vector< ColVariable * >{ & x } );
  } );
 int injected = 0;
 bool written = true;  // the applicator owned whenever it is written
 cssc.set_data_injector( [ & ]( Block * , const std::vector< double > & ) {
  ++injected;
  written = written && stoch.is_owned_by( cssc.id() );
  } );
 cssc.set_Block( &srb );
 int other = 0;  // the identity of another owner

 // a lock of another owner of the applicator in this thread
 ProbeSolver::applicator = &stoch;
 ProbeSolver::calls = 0;
 ProbeSolver::fail_at = 4;
 ProbeSolver::owned = true;
 check( stoch.lock( & other ) , "the applicator locked by another owner" );
 check( ( cssc.compute() == Solver::kBlockLocked ) &&
        ( ProbeSolver::calls == 0 ) ,
        "kBlockLocked under a lock of the applicator of another owner" );
 stoch.unlock( & other );

 // the applicator free: the 4th solve fails, and compute() throws
 bool thrown = false;
 try { cssc.compute(); }
 catch( const std::runtime_error & ) { thrown = true; }
 check( thrown , "compute() throws when the Solver of a scenario fails" );
 check( ( ProbeSolver::calls == 4 ) && ProbeSolver::owned ,
        "the applicator owned by the identity of the CSSC, and the inner "
        "Block locked by the Solver under it, at every solve" );
 check( ( injected == 4 ) && written ,
        "the applicator owned by the identity of the CSSC while written" );
 check( inner->get_registered_solvers().empty() ,
        "the Solver of the scenarios detached" );
 const bool free = stoch.lock( & other );
 check( free , "the applicator given back" );
 if( free )
  stoch.unlock( & other );
 const bool srb_free = srb.lock( & other );
 check( srb_free , "the ScenarioReductionBlock given back" );
 if( srb_free )
  srb.unlock( & other );
 cssc.set_Block( nullptr );
 }

/*--------------------------------------------------------------------------*/
// the pool chosen by init_representative_pool() with the Solver of a
// BlockSolverConfig read from a file: the instance of the non-uniform
// weights, whose optimal representatives are 0 and 11

static std::set< Index > pool_of( DiscreteScenarioSet * dss )
{
 const auto p = dss->get_selected_scenarios();
 return( std::set< Index >( p.begin() , p.end() ) );
 }

static void test_representative_pool( void )
{
 std::cout << "representative pool" << std::endl;
 const Scenarios sc = { { 10 } , { 0 } , { 11 } , { 1 } , { 12 } , { -1 } };
 const std::vector< double > w = { 0.05 , 0.5 , 0.1 , 0.15 , 0.05 , 0.15 };

 auto dss = make_dss( sc , w );
 auto * bsc = dynamic_cast< BlockSolverConfig * >(
                     Configuration::deserialize( "SRBSCfg-dupacova.txt" ) );
 check( bsc , "SRBSCfg-dupacova.txt is a BlockSolverConfig" );
 if( ! bsc )
  return;
 dss->set_solver_config( bsc );

 for( int round : { 1 , 2 } ) {
  const auto tag = std::string( round == 1 ? "first" : "second" ) +
                   " call with K = 2";
  dss->init_representative_pool( 2 );
  check( pool_of( dss.get() ) == std::set< Index >{ 1 , 2 } ,
         tag + ": the representatives of the Solver" );
  const auto pw = dss->get_pool_weights();
  const auto sel = dss->get_selected_scenarios();
  bool mass = ( pw.size() == 2 ) && ( sel.size() == 2 );
  for( std::size_t k = 0 ; mass && k < 2 ; ++k )
   mass = std::abs( pw[ k ] - ( sel[ k ] == 1 ? 0.8 : 0.2 ) ) <= 1e-9;
  check( mass , tag + ": the weights are the masses of the clusters" );
  }

 // another K: the whole set is reduced again, not the 2 of before
 dss->init_representative_pool( 3 );
 check( dss->get_selected_scenarios().size() == 3 ,
        "K = 3 after K = 2: 3 representatives" );

 // no restriction: the whole set, with its own weights
 dss->init_representative_pool();
 const auto sel = dss->get_selected_scenarios();
 const auto pw = dss->get_pool_weights();
 bool whole = ( sel.size() == sc.size() ) && ( pw.size() == sc.size() );
 for( std::size_t i = 0 ; whole && i < sc.size() ; ++i )
  whole = ( sel[ i ] == i ) && ( std::abs( pw[ i ] - w[ i ] ) <= 1e-9 );
 check( whole , "INFScenario: the whole set with its weights" );

 // the method of the file: the baseline, the two heaviest scenarios
 auto * base = dynamic_cast< BlockSolverConfig * >(
                     Configuration::deserialize( "SRBSCfg-baseline.txt" ) );
 check( base , "SRBSCfg-baseline.txt is a BlockSolverConfig" );
 if( ! base )
  return;
 dss->set_solver_config( base );
 dss->init_representative_pool( 2 );
 const auto bp = pool_of( dss.get() );
 check( bp.count( 1 ) && ( bp.count( 3 ) || bp.count( 5 ) ) ,
        "intAlgorithm 0 of the file: the two heaviest scenarios" );
 }

/*--------------------------------------------------------------------------*/
// intAlgorithm out of [ 0 , 3 ] is refused

static void test_parameters( void )
{
 std::cout << "parameters" << std::endl;
 ScenarioReductionSolver srs;
 check( srs.get_int_par( srs.int_par_str2idx( "intAlgorithm" ) ) == 1 ,
        "intAlgorithm is Dupacova by default" );
 bool thrown = false;
 try { srs.set_par( ScenarioReductionSolver::intAlgorithm , 4 ); }
 catch( const std::invalid_argument & ) { thrown = true; }
 check( thrown , "intAlgorithm = 4 is refused" );
 }

/*--------------------------------------------------------------------------*/

int main( void )
{
 const std::vector< std::pair< void ( * )( void ) , std::string > > tests = {
  { test_K_equals_N , "K = N" } ,
  { test_K_equals_1 , "K = 1" } ,
  { test_identical_scenarios , "identical scenarios" } ,
  { test_nonuniform_weights , "non-uniform weights" } ,
  { test_invalid_K , "invalid K" } ,
  { test_nonfinite_scenario , "non-finite scenario" } ,
  { test_lock , "lock" } ,
  { test_cssc_lock , "CSSC lock" } ,
  { test_cssc_applicator_lock , "CSSC applicator lock" } ,
  { test_representative_pool , "representative pool" } ,
  { test_parameters , "parameters" } };

 for( const auto & [ t , name ] : tests )
  try { t(); }
  catch( const std::exception & e ) {
   check( false , name + " threw: " + e.what() );
   }

 std::cout << ( failures ? "FAILED: " : "PASSED: " ) << failures
           << " failure(s)" << std::endl;
 return( failures == 0 ? 0 : 1 );
 }

/*--------------------------------------------------------------------------*/
/*------------------------- End File unit_test.cpp -------------------------*/
/*--------------------------------------------------------------------------*/
