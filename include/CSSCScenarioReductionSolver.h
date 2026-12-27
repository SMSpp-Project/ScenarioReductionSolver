/*--------------------------------------------------------------------------*/
/*------------------- File CSSCScenarioReductionSolver.h -------------------*/
/*--------------------------------------------------------------------------*/
/** @file
 * Fully generic implementation of the Cost-Space Scenario Clustering (CSSC)
 * algorithm: given a pool of N scenarios of a two-stage stochastic program,
 * select K representative scenarios (and an assignment of every scenario to
 * the representative that best approximates it) so that solving the reduced
 * K-scenario problem is a good proxy for solving the full N-scenario one.
 *
 * This class works with any TwoStageStochasticBlock whose inner Block can be
 * solved by a registered MILPSolver. It reads which ColVariable(s) are
 * here-and-now (first-stage) directly from the TwoStageStochasticBlock's own
 * AbstractPath metadata, so no problem-specific code is required in the
 * common case. A custom VarExtractor (see set_var_extractor()) can still be
 * supplied to override this, e.g. when that metadata is known to be
 * unreliable for a given instance.
 *
 * ### Algorithm
 *
 * -  compute_generic_V_matrix() (Step 1): build the N x N cost-space matrix
 *    V, where V[i][j] is the cost of solving scenario j's recourse problem
 *    with the here-and-now decision fixed at scenario i's own optimum
 *    (V[i][i] is scenario i solved on its own, nothing fixed).
 * -  solve_cssc_milp() (Step 2): given V, solve a small MILP that
 *    partitions the N scenarios into K clusters, one representative per
 *    cluster, minimizing the average within-cluster cost discrepancy:
 *    \f[
 *      \min \frac{1}{N} \sum_{j} t_j \quad \mbox{s.t.} \quad
 *      t_j \ge \Bigl| \sum_{i} ( V_{ji} - V_{jj} ) x_{ij} \Bigr| \,,\;
 *      x_{ij} \le u_j \,,\; x_{jj} = u_j \,,\;
 *      \sum_j x_{ij} = 1 \,,\; \sum_j u_j = K \,,\;
 *      x , u \in \{ 0 , 1 \} \,,
 *    \f]
 *    where \f$ u_j = 1 \f$ if scenario \f$ j \f$ is a representative,
 *    \f$ x_{ij} = 1 \f$ if scenario \f$ i \f$ is in its cluster, and
 *    \f$ x_{ij} = 0 \f$ is fixed when the decision of \f$ j \f$ is
 *    infeasible for \f$ i \f$; the absolute value is taken of the sum, so
 *    that deviations of opposite sign within a cluster cancel. This is the
 *    cost-space scenario clustering of [Keutchayan, Ortmann and Rei,
 *    "Problem-driven scenario clustering in stochastic optimization",
 *    Comput. Manag. Sci. 20 (2023), article 13]. The MILP is solved by the
 *    Solver of the BlockSolverConfig of set_milp_config(), with time limit
 *    set_milp_time_limit() (120 s by default, none if not positive): on
 *    kStopTime or kStopIter the best feasible clustering is taken, and if
 *    there is none compute() throws std::runtime_error.
 *
 * With the probabilities \f$ p_i \f$ of the pool (those of the
 * DiscreteScenarioSet, normalized), the deviation of scenario \f$ i \f$
 * enters the sum of cluster \f$ j \f$ multiplied by \f$ N p_i \f$, which
 * is 1 for the uniform probabilities of the MILP above, so that each
 * cluster is charged the probability-weighted discrepancy of its members;
 * the representatives get the probabilities of their clusters. K is
 * set_nb_reduced(), or, if that is not called (or is given 0),
 * ScenarioReductionBlock::get_nb_reduced(). get_var_value() is not the
 * value of the MILP: it is
 * \f$ \sum_i p_i \min_{ j \in R } \| \xi_i - \xi_j \|_2^\ell \f$,
 * with \f$ \ell \f$ from DiscreteScenarioSet::get_ell(), i.e., the
 * \f$ \ell \f$-th power of the \f$ \ell \f$-Wasserstein distance from the
 * pool to the best distribution supported on the representatives, the
 * measure that ScenarioReductionSolver minimizes, so that the two can be
 * compared.
 *
 * ### How to use
 *
 * @code
 *   auto cssc = std::make_unique< CSSCScenarioReductionSolver >();
 *   cssc->set_milp_config( bsc );            // solver config
 *   cssc->set_nb_reduced( K );               // number of representatives
 *   cssc->set_Block( srb );                  // ScenarioReductionBlock
 *   cssc->compute();                         // uses the generic extractor
 *   cssc->get_var_solution();
 * @endcode
 *
 * set_var_extractor() only needs to be called to override the generic
 * behaviour, e.g.:
 *
 * @code
 *   cssc->set_var_extractor( []( Block * inner ) {
 *       auto * my_block = dynamic_cast< MyBlock * >( inner );
 *       std::vector< ColVariable * > vars;
 *       // ...
 *       return vars;
 *   } );
 * @endcode
 *
 * The ScenarioReductionBlock requires a TwoStageStochasticBlock (set via
 * set_stochastic_block()) and a DiscreteScenarioSet (set via
 * set_scenario_generator()); the StochasticBlock that writes the data of a
 * scenario into the inner Block (the scenario applicator) is the one set
 * via set_scenario_applicator(), if any, and otherwise a private copy of
 * that of the TwoStageStochasticBlock [see set_Block()].
 *
 * The same holds when the Solver is attached by a BlockSolverConfig, e.g.,
 * the one that DiscreteScenarioSet::init_representative_pool() applies to
 * its ScenarioReductionBlock, which carries the TwoStageStochasticBlock
 * given to DiscreteScenarioSet::set_Block(): the BlockSolverConfig of the
 * inner Block and of the MILP is the "extra" Configuration of the
 * ComputeConfig [see set_ComputeConfig()], and the parameters
 * intFixWithMod and dblMILPTimeLim are those of
 * set_fix_with_modification() and set_milp_time_limit(); SRBSCfg-cssc.txt
 * and CSSCCfg.txt in tests/TwoStageStochasticBlock of the SMS++ umbrella
 * are such a BlockSolverConfig and its ComputeConfig.
 *
 * The VarExtractor and the DataInjector are callables, hence they can only
 * be given by set_var_extractor() and set_data_injector(): a configuration
 * file gives the generic extractor, and it has to ask for the reload mode
 * (intFixWithMod 0), since in the default one with no DataInjector the
 * Solver of the inner Block is not told that the data have changed.
 *
 * \author Minh Duc Pham \n
 *         Dipartimento di Informatica \n
 *         Universita' di Pisa \n
 */
/*--------------------------------------------------------------------------*/

#ifndef __CSSCScenarioReductionSolver
#define __CSSCScenarioReductionSolver

/*--------------------------------------------------------------------------*/

#include "BlockSolverConfig.h"
#include "ColVariable.h"
#include "DiscreteScenarioSet.h"
#include "ScenarioReductionBlock.h"
#include "Solver.h"
#include "StochasticBlock.h"
#include "TwoStageStochasticBlock.h"

#include <functional>
#include <memory>
#include <vector>

/*--------------------------------------------------------------------------*/

namespace SMSpp_di_unipi_it {

/*--------------------------------------------------------------------------*/
/*------------------- CLASS CSSCScenarioReductionSolver --------------------*/
/*--------------------------------------------------------------------------*/

class CSSCScenarioReductionSolver : public Solver {

public:

/*--------------------------------------------------------------------------*/

 using Index    = unsigned int;
 using OFValue  = RealObjective::OFValue;

 /** Callable: receives the inner Block (after generate_abstract_variables())
  * and returns pointers to all here-and-now (first-stage) ColVariables.
  * This is the one piece of problem-specific knowledge the caller must
  * supply, there is no generic way to tell "first-stage" variables apart
  * from the rest without knowing what the Block represents. Examples:
  *   - a facility-location problem: pointers to the y[0]...y[nf-1] "open
  *     facility f?" variables of CapacitatedFacilityLocationBlock;
  *   - a unit-commitment problem: pointers to the u[0]...u[T-1] commitment
  *     variables of each ThermalUnitBlock. */
 using VarExtractor = std::function< std::vector< ColVariable * >( Block * ) >;

/*--------------------------------------------------------------------------*/

 CSSCScenarioReductionSolver() = default;

 ~CSSCScenarioReductionSolver() override { delete f_milp_config; }

/*--------------------------------------------------------------------------*/

 /** Attach to a ScenarioReductionBlock. \p block must be a
  * ScenarioReductionBlock carrying a TwoStageStochasticBlock and a
  * DiscreteScenarioSet, nothing more specific is required, regardless of
  * the underlying problem type. The scenario applicator is the
  * StochasticBlock of ScenarioReductionBlock::get_scenario_applicator(), if
  * any; otherwise it is a copy, owned by this Solver and with no father, of
  * the StochasticBlock of the TwoStageStochasticBlock (the
  * "StochasticBlock" group of its netCDF description, read back from an
  * in-memory image of it), so that the data of the scenarios and the
  * Solver that Step 1 writes and attaches into its inner Block never touch
  * the TwoStageStochasticBlock nor send Modification to its Solver. Throws
  * std::invalid_argument if a component of a scenario of the pool is not
  * finite, since the difference of two infinite components is NaN. */
 void set_Block( Block * block ) override;

 /** Run CSSC: Step 1 (V matrix) + Step 2 (MILP partitioning). The Block
  * is read_lock()-ed for the whole call, unless the identity of the Solver
  * owns it already [see Block::is_owned_by()]: kBlockLocked is returned if
  * it cannot be. The scenario applicator [see set_Block()], which is not
  * a sub-Block of the ScenarioReductionBlock and which Step 1 writes
  * (StochasticBlock::set_data(), the types and the fixing of the
  * here-and-now variables), is lock()-ed by the identity of the Solver
  * while it is written, after the Solver of set_milp_config() has been
  * attached to its inner Block and before it is detached, and that
  * identity is lent to them [see Solver::LentId], so that they find the
  * inner Block owned rather than locked by someone else; kBlockLocked is
  * returned if the applicator cannot be locked. Both the applicator and the
  * identity are given back also when an exception leaves Step 1, and the
  * Solver attached detached. */
 int compute( bool changedvars = false ) override;

 /** Write the solution (representatives + assignments + weights) into the
  * ScenarioReductionBlock. */
 void get_var_solution( Configuration * solc = nullptr ) override;

 bool has_var_solution() override { return( ! ind_red.empty() ); }

 /** Returns the ell-th power of the ell-Wasserstein distance between the
  * pool and the best distribution supported on the representatives [see
  * the file notes], not the value of the MILP. */
 OFValue get_var_value() override { return( f_solution_value ); }

/*--------------------------------------------------------------------------*/
 /// public enum for the int parameters of CSSCScenarioReductionSolver
 enum int_par_type_CSSC {
  intFixWithMod = intLastAlgPar ,  ///< see set_fix_with_modification()
  intLastCSSCPar  ///< first allowed int parameter for derived classes
  };

 /// public enum for the double parameters of CSSCScenarioReductionSolver
 enum dbl_par_type_CSSC {
  dblMILPTimeLim = dblLastAlgPar ,  ///< see set_milp_time_limit()
  dblLastCSSCPar  ///< first allowed double parameter for derived classes
  };

/*--------------------------------------------------------------------------*/
 /// sets the ComputeConfig, whose "extra" Configuration is the MILP one
 /** Sets the parameters [see set_par()] and then, if the "extra"
  * Configuration of \p scfg is a BlockSolverConfig, a copy of it becomes
  * the one of set_milp_config(); an "extra" Configuration of any other type
  * is refused with std::invalid_argument, while none leaves the one there
  * as it is. */
 void set_ComputeConfig( const ComputeConfig * scfg = nullptr ) override;

/*--------------------------------------------------------------------------*/
 /// sets the int parameters
 /** Besides those of Solver, the int parameter intFixWithMod (0 or 1, 1 by
  * default, see set_fix_with_modification()); a value out of range throws
  * std::invalid_argument. */

 void set_par( idx_type par , int value ) override;

 /// sets the double parameters
 /** Besides those of Solver, the double parameter dblMILPTimeLim (120 by
  * default, see set_milp_time_limit()). */

 void set_par( idx_type par , double value ) override;

 using Solver::set_par;
 using Solver::get_int_par;
 using Solver::get_dbl_par;

 [[nodiscard]] idx_type get_num_int_par( void ) const override {
  return( idx_type( intLastCSSCPar ) );
  }

 [[nodiscard]] idx_type get_num_dbl_par( void ) const override {
  return( idx_type( dblLastCSSCPar ) );
  }

 [[nodiscard]] int get_dflt_int_par( idx_type par ) const override {
  if( par == intFixWithMod )
   return( 1 );
  return( Solver::get_dflt_int_par( par ) );
  }

 [[nodiscard]] double get_dflt_dbl_par( idx_type par ) const override {
  if( par == dblMILPTimeLim )
   return( 120 );
  return( Solver::get_dflt_dbl_par( par ) );
  }

 [[nodiscard]] int get_int_par( idx_type par ) const override {
  if( par == intFixWithMod )
   return( f_fix_with_mod ? 1 : 0 );
  return( Solver::get_int_par( par ) );
  }

 [[nodiscard]] double get_dbl_par( idx_type par ) const override {
  if( par == dblMILPTimeLim )
   return( f_milp_time_limit );
  return( Solver::get_dbl_par( par ) );
  }

 [[nodiscard]] idx_type
 int_par_str2idx( const std::string & name ) const override {
  if( name == "intFixWithMod" )
   return( intFixWithMod );
  return( Solver::int_par_str2idx( name ) );
  }

 [[nodiscard]] idx_type
 dbl_par_str2idx( const std::string & name ) const override {
  if( name == "dblMILPTimeLim" )
   return( dblMILPTimeLim );
  return( Solver::dbl_par_str2idx( name ) );
  }

 [[nodiscard]] const std::string &
 int_par_idx2str( idx_type idx ) const override {
  static const std::string fwm = "intFixWithMod";
  if( idx == intFixWithMod )
   return( fwm );
  return( Solver::int_par_idx2str( idx ) );
  }

 [[nodiscard]] const std::string &
 dbl_par_idx2str( idx_type idx ) const override {
  static const std::string mtl = "dblMILPTimeLim";
  if( idx == dblMILPTimeLim )
   return( mtl );
  return( Solver::dbl_par_idx2str( idx ) );
  }

/*--------------------------------------------------------------------------*/

 /** Transfer ownership of the BlockSolverConfig used for both Step 1
  * sub-problem solves and the Step 2 partitioning MILP. */
 void set_milp_config( BlockSolverConfig * cfg ) {
  delete f_milp_config;
  f_milp_config = cfg;
  }

 /** Optional: register a problem-specific variable extractor. The lambda
  * receives the inner Block (fully initialised via
  * generate_abstract_variables) and must return ColVariable* pointers to all
  * here-and-now variables.
  *
  * If never called, the solver falls back to a generic extractor that reads
  * the here-and-now AbstractPaths directly from the TwoStageStochasticBlock
  * (see set_Block()) and resolves them against the inner Block it is
  * actually solving. This works for any problem type, provided the TSSB's
  * StaticAbstractPath metadata is correct, only override this if you need to
  * bypass that (e.g. metadata known to be broken, or a custom selection of
  * variables). */
 void set_var_extractor( VarExtractor extractor ) {
  f_var_extractor = std::move( extractor );
  }

 /** Required in direct-notification mode (set_fix_with_modification(true),
  * the default); unused in reload mode. Registers the callable responsible
  * for telling the inner Block's attached Solver that scenario data just
  * changed, using whatever targeted Modification the Block type exposes
  * for the purpose. Called right after every StochasticBlock::set_data(),
  * with the inner Block and the just-injected scenario data vector, while
  * the applicator is lock()-ed by the identity of this Solver [see
  * compute()], which the callable cannot lock under another one. */
 using DataInjector = std::function< void( Block * ,
                                           const std::vector< double > & ) >;
 void set_data_injector( DataInjector injector ) {
  f_data_injector = std::move( injector );
  }

 /** Set the number of representative scenarios K (must be called before
  * compute(); must satisfy 0 < K <= N). */
 void set_nb_reduced( int K ) { f_K = K; }

 /** Wall-clock time limit (seconds) for the Step-2 partitioning MILP, as
  * dblMILPTimeLim. */
 void set_milp_time_limit( double seconds ) { f_milp_time_limit = seconds; }

 /** Chooses how Step 1 tells the Solver of the inner Block that the data
  * of a scenario have been written: true (the default), the data are
  * written with no Modification and only the DataInjector of
  * set_data_injector(), if any, sends the targeted one (with none, the
  * Solver is not told); false, the data are written with their
  * Modifications and an NBModification of the inner Block follows, so that
  * the Solver reloads it. As intFixWithMod (1 = true). */
 void set_fix_with_modification( bool fwm ) { f_fix_with_mod = fwm; }

/*--------------------------------------------------------------------------*/

private:

 TwoStageStochasticBlock * f_tssb             = nullptr;
 StochasticBlock         * f_stoch_applicator = nullptr;

 /** The copy of the StochasticBlock of the TwoStageStochasticBlock that is
  * the scenario applicator when the ScenarioReductionBlock gives none [see
  * set_Block()]; owned, with no father. */
 std::unique_ptr< Block > f_own_applicator;
 BlockSolverConfig       * f_milp_config      = nullptr;
 VarExtractor              f_var_extractor;

 /** Direct-notification mode: sends the targeted Modification right after
  * each StochasticBlock::set_data() (see set_data_injector()). */
 DataInjector f_data_injector;

 /** true = direct-notification mode, false = reload mode (see
  * set_fix_with_modification()). */
 bool f_fix_with_mod = true;

 /** Step-2 MILP wall-clock time limit (s); <= 0 disables it. */
 double f_milp_time_limit = 120.0;

 int f_N = 0;  ///< total scenarios in pool
 int f_K = 0;   ///< target number of representatives, 0 = the Block's
 int f_Kc = 0;  ///< the K of the current compute()

 /** Pool index mapping: relative [0..f_N-1] → absolute DSS scenario index. */
 std::vector< Index > f_pool_map;

 /** Scenario weights, the normalised ones of the pool of the DSS. */
 std::vector< double > f_weights;

 /** Pairwise ground costs ||xi_i - xi_j||_2^ell, ell = get_ell(). */
 std::vector< std::vector< double > > f_dist;

 /** Solution state (set by solve_cssc_milp, read by get_var_solution). */
 std::vector< bool >  reduced_atoms;
 std::vector< Index > ind_red;            ///< representatives (relative)
 std::vector< Index > f_representatives;  ///< = ind_red (get_var_solution)
 std::vector< Index > f_assignments;     ///< assignment[i] = relative rep
                                         ///< index
 std::vector< Index > indices_to_choose; ///< non-representative indices

 double f_solution_value = 0.0;  ///< see get_var_value()

 std::vector< std::vector< double > > f_V_matrix;

 /** Generic fallback for set_var_extractor(): resolves the TSSB's own
  * here-and-now AbstractPaths (get_paths_to_static_here_and_now_vars())
  * against the given Block. The paths are relative descriptions ("go into
  * nested Block #k, then Variable group X"), so the same list resolves
  * correctly whether \p block is one of the TSSB's own scenario copies or
  * the separate live Block the solver actually reuses in Step 1. */
 std::vector< ColVariable * > generic_var_extractor( Block * block ) const;

 /** Step 1: build the NxN cost-space matrix \p V (V[i][j] = cost of
  * scenario i's optimal first-stage applied to scenario j), reusing one
  * inner Block with incremental scenario injection
  * (StochasticBlock::set_data(), optionally followed by the registered
  * DataInjector), with the applicator locked as told in compute(); false
  * is returned if it cannot be locked. */
 bool compute_generic_V_matrix( std::vector< std::vector< double > > & V );

 /** Step 2: solve the MILP partitioning problem (fully generic, uses only
  * SMS++ AbstractBlock / ColVariable / LinearFunction / FRowConstraint). */
 void solve_cssc_milp( const std::vector< std::vector< double > > & V );

 void update_reduced_atoms() {
  std::fill( reduced_atoms.begin() , reduced_atoms.end() , false );
  for( auto r : ind_red ) reduced_atoms[ r ] = true;
  }

 SMSpp_insert_in_factory_h;

 };  // end( class CSSCScenarioReductionSolver )

}  // end( namespace SMSpp_di_unipi_it )

#endif  /* CSSCScenarioReductionSolver.h included */

/*--------------------------------------------------------------------------*/
/*----------------- End File CSSCScenarioReductionSolver.h -----------------*/
/*--------------------------------------------------------------------------*/
