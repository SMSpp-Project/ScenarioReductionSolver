/*--------------------------------------------------------------------------*/
/*--------------------- File ScenarioReductionSolver.h ---------------------*/
/*--------------------------------------------------------------------------*/
/** @file
 * Fully generic heuristic scenario reduction
 * solver: the four heuristic methods Baseline, Dupacova (forward selection),
 * BestFit and FirstFit (local search), selecting K representative scenarios by
 * minimising the (weighted) Wasserstein distance to the full set.
 *
 * ### The problem
 *
 * Given the N scenarios \f$ \xi_1 , \dots , \xi_N \f$ of the pool of the
 * DiscreteScenarioSet, with probabilities \f$ p_i \f$ (those of its pool,
 * normalized), and the ground cost
 * \f$ c_{ij} = \| \xi_i - \xi_j \|_2^\ell \f$ with \f$ \ell \f$ given by
 * DiscreteScenarioSet::get_ell() (1 by default), every method chooses a set
 * \f$ R \f$ of K scenarios that makes small
 * \f[
 *   D( R ) = \sum_{ i = 1 }^N p_i \min_{ j \in R } c_{ij} \;,
 * \f]
 * the \f$ \ell \f$-th power of the \f$ \ell \f$-Wasserstein distance
 * between the distribution of the pool and the best one supported on
 * \f$ R \f$, which gives each \f$ j \in R \f$ the probabilities of the
 * scenarios nearest to it; for \f$ \ell = 1 \f$ this is the optimal
 * redistribution of [Dupacova, Groewe-Kuska and Roemisch, "Scenario
 * reduction in stochastic programming: an approach using probability
 * metrics", Math. Programming 95(3) (2003), 493-511], and get_var_solution()
 * gives these assignments and weights. get_var_value() returns
 * \f$ D( R ) \f$. The methods are:
 *
 * - Baseline: the K scenarios of largest probability, regardless of the
 *   distances;
 *
 * - Dupacova: the forward selection of Dupacova et al. (2003), as in
 *   [Heitsch and Roemisch, "Scenario reduction algorithms in stochastic
 *   programming", Comput. Optim. Appl. 24 (2003), 187-206]: starting from
 *   \f$ R = \emptyset \f$, K times the scenario \f$ j \notin R \f$ that
 *   minimizes \f$ D( R \cup \{ j \} ) \f$ is added to \f$ R \f$, in
 *   \f$ O( K N^2 ) \f$ time;
 *
 * - BestFit and FirstFit: a local search from K scenarios drawn at random
 *   (by the generator of set_seed()), which swaps a \f$ i \in R \f$ with a
 *   \f$ j \notin R \f$ as long as the swap decreases \f$ D \f$: BestFit
 *   takes the swap of least \f$ D \f$ among all, FirstFit the first one
 *   that decreases it (in the order of \f$ R \f$, shuffled at every pass if
 *   set_shuffle( true )); both stop at a local minimum w.r.t. single swaps,
 *   the K-medoids swap of the partitioning around medoids, which is our
 *   choice of local search rather than a method of the papers above.
 *
 * K is set_nb_reduced(), or, if that is not called (or is given 0),
 * ScenarioReductionBlock::get_nb_reduced(); compute() throws
 * std::logic_error unless \f$ 0 < K \le N \f$. The method is the int
 * parameter intAlgorithm (Dupacova by default), and intShuffle (0) and
 * intSeed (12345) are those of set_shuffle() and set_seed(): being
 * parameters, they can be given by a ComputeConfig of a BlockSolverConfig,
 * which is how DiscreteScenarioSet::init_representative_pool() is told
 * which method to use.
 *
 * The solver reads the scenario vectors directly from the
 * DiscreteScenarioSet held by the ScenarioReductionBlock, as
 * CSSCScenarioReductionSolver does, and builds from them the weights and
 * the distance matrix; it therefore works unchanged for CFL, UC, or any
 * other problem, and no problem-specific Block is needed.
 *
 * ### How to use
 * @code
 *   auto srs = std::make_unique< ScenarioReductionSolver >();
 *   srs->set_nb_reduced( K );
 *   srs->set_algorithm( ScenarioReductionSolver::Algorithm::Dupacova );
 *   srs->set_Block( srb );          // ScenarioReductionBlock (with DSS)
 *   srs->compute();
 *   srs->get_var_solution();        // writes ScenarioReductionBlockSolution
 * @endcode
 *
 * \author Minh Duc Pham \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 */
/*--------------------------------------------------------------------------*/

#ifndef __ScenarioReductionSolver
#define __ScenarioReductionSolver

/*--------------------------------------------------------------------------*/

#include "DiscreteScenarioSet.h"
#include "Objective.h"
#include "ScenarioReductionBlock.h"
#include "Solver.h"

#include <random>
#include <tuple>
#include <vector>

/*--------------------------------------------------------------------------*/

namespace SMSpp_di_unipi_it {

/*--------------------------------------------------------------------------*/
/*--------------------- CLASS ScenarioReductionSolver ----------------------*/
/*--------------------------------------------------------------------------*/

class ScenarioReductionSolver : public Solver {

public:

/*--------------------------------------------------------------------------*/

 using Index   = unsigned int;
 using OFValue = RealObjective::OFValue;

 /** Available distribution-driven scenario reduction algorithms. */
 enum class Algorithm {
  Baseline = 0 ,  ///< select the K highest-weight scenarios
  Dupacova = 1 ,  ///< Dupacova forward selection (default)
  BestFit  = 2 ,  ///< local search, best-improvement swap
  FirstFit = 3    ///< local search, first-improvement swap
  };

/*--------------------------------------------------------------------------*/

 /// public enum for the int parameters of ScenarioReductionSolver
 enum int_par_type_SRS {
  intAlgorithm = intLastAlgPar ,  ///< the Algorithm, by its int value
  intShuffle ,                    ///< FirstFit shuffles R at every pass
  intSeed ,                       ///< seed of the local searches
  intLastSRSPar  ///< first allowed int parameter for derived classes
  };

/*--------------------------------------------------------------------------*/

 ScenarioReductionSolver()           = default;
 ~ScenarioReductionSolver() override = default;

/*--------------------------------------------------------------------------*/

 /** Attach to a ScenarioReductionBlock.  Reads the scenario vectors from its
  * DiscreteScenarioSet and builds the pairwise (Euclidean) distance matrix and
  * the weights of its pool.  Call set_nb_reduced() before compute().
  * Throws std::invalid_argument if a component of a scenario of the pool is
  * not finite, since the difference of two infinite components is NaN. */
 void set_Block( Block * block ) override;

 /** Run the selected heuristic.  Returns kOK on success. The Block is
  * read_lock()-ed for the whole call, unless the identity of the Solver
  * owns it already [see Block::is_owned_by()]: kBlockLocked is returned if
  * it cannot be. */
 int compute( bool changedvars = false ) override;

 /** Write the solution (representatives + assignments + weights) into the
  * ScenarioReductionBlock. */
 void get_var_solution( Configuration * solc = nullptr ) override;

 bool has_var_solution() override { return( ! ind_red.empty() ); }

 OFValue get_var_value() override { return( f_solution_value ); }

/*--------------------------------------------------------------------------*/

 /** Number of representative scenarios K (0 < K <= N); with 0, the
  * default, K is ScenarioReductionBlock::get_nb_reduced(). */
 void set_nb_reduced( int K ) { f_K = K; }

 /** Select the algorithm (enum or its int value 0..3, see Algorithm:
  * Baseline=0, Dupacova=1, BestFit=2, FirstFit=3), as intAlgorithm. */
 void set_algorithm( Algorithm a ) { f_algo = a; }
 void set_algorithm( int a ) { set_par( intAlgorithm , a ); }

 /** FirstFit only: shuffle the representative order each pass, as
  * intShuffle. */
 void set_shuffle( bool s ) { f_shuffle = s; }

 /** Seed for the local-search random initialisation / shuffling, as
  * intSeed. */
 void set_seed( unsigned int s ) { f_seed = s; f_rng.seed( s ); }

/*--------------------------------------------------------------------------*/
 /// sets the int parameters
 /** Besides those of Solver, the int parameters are intAlgorithm (the int
  * value of the Algorithm, 1 = Dupacova by default), intShuffle (0 or 1, 0
  * by default, see set_shuffle()) and intSeed (12345 by default, see
  * set_seed()), so that a ComputeConfig, hence a BlockSolverConfig, can
  * set them; a value out of range throws std::invalid_argument. */

 void set_par( idx_type par , int value ) override;

 using Solver::set_par;
 using Solver::get_int_par;

/*--------------------------------------------------------------------------*/

 [[nodiscard]] idx_type get_num_int_par( void ) const override {
  return( idx_type( intLastSRSPar ) );
  }

 [[nodiscard]] int get_dflt_int_par( idx_type par ) const override {
  if( par == intAlgorithm )
   return( int( Algorithm::Dupacova ) );
  if( par == intShuffle )
   return( 0 );
  if( par == intSeed )
   return( 12345 );
  return( Solver::get_dflt_int_par( par ) );
  }

 [[nodiscard]] int get_int_par( idx_type par ) const override {
  if( par == intAlgorithm )
   return( int( f_algo ) );
  if( par == intShuffle )
   return( f_shuffle ? 1 : 0 );
  if( par == intSeed )
   return( int( f_seed ) );
  return( Solver::get_int_par( par ) );
  }

 [[nodiscard]] idx_type int_par_str2idx( const std::string & name )
  const override {
  if( name == "intAlgorithm" )
   return( intAlgorithm );
  if( name == "intShuffle" )
   return( intShuffle );
  if( name == "intSeed" )
   return( intSeed );
  return( Solver::int_par_str2idx( name ) );
  }

 [[nodiscard]] const std::string & int_par_idx2str( idx_type idx )
  const override {
  static const std::string alg = "intAlgorithm";
  static const std::string shf = "intShuffle";
  static const std::string sed = "intSeed";
  if( idx == intAlgorithm )
   return( alg );
  if( idx == intShuffle )
   return( shf );
  if( idx == intSeed )
   return( sed );
  return( Solver::int_par_idx2str( idx ) );
  }

/*--------------------------------------------------------------------------*/

private:

 int   f_K   = 0;          ///< requested number of representatives
 Index nb_atoms   = 0;     ///< total scenarios N
 Index nb_reduced = 0;     ///< = f_K, validated in compute()
 Algorithm f_algo = Algorithm::Dupacova;
 bool  f_shuffle  = false;
 unsigned int f_seed = 12345u;  ///< seed of f_rng [see set_seed()]
 std::mt19937 f_rng{ 12345u };  ///< deterministic by default (reproducible)

 /** Pairwise (weighted-able) distance matrix between scenario vectors. */
 std::vector< std::vector< double > > f_dist;
 /** Scenario weights, the normalised ones of the pool of the DSS. */
 std::vector< double > f_weights;
 /** Relative pool index [0..N-1] -> absolute DSS scenario index. */
 std::vector< Index > f_pool_map;

 std::vector< Index > ind_red;            ///< representatives (relative)
 std::vector< Index > indices_to_choose;  ///< non-representative indices
 std::vector< bool >  reduced_atoms;      ///< mask of representatives
 double f_solution_value = 0.0;           ///< D( R ), see the file notes

 /*-------- ported algorithms (operate only on f_dist / f_weights) ---------*/
 int    compute_dupacova();
 int    compute_baseline();
 int    compute_local_search();
 double init_local_search();

 std::tuple< int , int > pick_dupacova(
  const std::vector< double > & min_cost );

 std::tuple< Index , Index , double > pick_ij_bestfit( double curr_d );
 std::pair< Index , double > bestfit_selection(
  const std::vector< Index > & curr_indices );

 std::tuple< Index , Index , double > pick_ij_firstfit( double curr_d );
 std::pair< Index , double > firstfit_selection(
  const std::vector< Index > & curr_indices , double curr_d );

 void swap_indices( Index i , Index j );
 void update_reduced_atoms();

 SMSpp_insert_in_factory_h;

 };  // end( class ScenarioReductionSolver )

}  // end( namespace SMSpp_di_unipi_it )

#endif  /* ScenarioReductionSolver.h included */

/*--------------------------------------------------------------------------*/
/*------------------- End File ScenarioReductionSolver.h -------------------*/
/*--------------------------------------------------------------------------*/
