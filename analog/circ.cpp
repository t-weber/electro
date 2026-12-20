/**
 * calculates simple circuits
 * @author Tobias Weber <tobias.weber@tum.de>
 * @date 12-december-2026
 * @license see 'LICENSE' file
 */

// clang++ -std=c++20 -Wall -Weffc++ -Wextra -I/opt/homebrew/include -o circ circ.cpp

#include <boost/units/systems/si/capacitance.hpp>
#include <boost/units/systems/si/inductance.hpp>
#include <boost/units/systems/si/codata/physico-chemical_constants.hpp>
#include <boost/units/systems/si/codata/electromagnetic_constants.hpp>
#include <boost/units/io.hpp>
#include <boost/units/cmath.hpp>

#include <utility>
#include <cmath>
#include <iostream>
#include <fstream>
#include <iomanip>

#include "libs/tensor.h"
#include "libs/matrix_algos.h"



// ----------------------------------------------------------------------------
// linear component formulas
// ----------------------------------------------------------------------------
/**
 * resistor, I = (1/R) * V
 * returns the constant current (= 0) and the linear conductivity
 */
template<class t_resistivity, class t_real = double>
auto resistor_current_cond(t_resistivity R)
{
	return std::make_pair(t_real(0)*boost::units::si::ampere, t_real(1) / R);
}


/**
 * capacitor, I = C * dV/dt
 */
template<class t_capacity, class t_time, class t_voltage, class t_current,
	class t_real = double, class t_size = std::size_t>
t_current capacitor_current(t_capacity C, t_time delta_t, t_voltage delta_V, t_current I_n, t_size iter)
{
	if(iter < 1)
		return C * delta_V / delta_t;
	else
		return t_real(2) * C * delta_V/delta_t - I_n;
}


/**
 * capacitor, I = C * dV/dt, linearised
 */
template<class t_capacity, class t_time, class t_voltage, class t_current,
	class t_real = double, class t_size = std::size_t>
auto capacitor_current_cond(t_capacity C, t_time delta_t, t_voltage V, t_current I_n, t_size iter)
{
	if(iter < 1)
		return std::make_pair(C * V / delta_t, C / delta_t);
	else
		return std::make_pair(t_real(2)*C*V / delta_t + I_n, t_real(2)*C / delta_t);
}


/**
 * inductor, V = L * dI/dt
 */
template<class t_inductance, class t_time, class t_voltage, class t_current,
	class t_real = double, class t_size = std::size_t>
t_current inductor_current(t_inductance L, t_time delta_t, t_voltage V_n1, t_voltage V_n, t_current I_n, t_size iter)
{
	if(iter < 1)
		return delta_t / L * V_n1 + I_n;
	else
		return delta_t / (t_real(2)*L) * (V_n1 + V_n) + I_n;
}


/**
 * inductor, V = L * dI/dt, linearised
 */
template<class t_inductance, class t_time, class t_voltage, class t_current,
	class t_real = double, class t_size = std::size_t>
auto inductor_current_cond(t_inductance L, t_time delta_t, t_voltage V_n, t_current I_n, t_size iter)
{
	if(iter < 1)
		return std::make_pair(I_n, delta_t / L);
	else
		return std::make_pair(delta_t / (t_real(2)*L) * V_n + I_n, delta_t / (t_real(2)*L));
}


/**
 * battery with internal resistivity
 * returns the constant current and the linear conductivity
 */
template<class t_voltage, class t_resistivity, class t_real = double>
auto battery_current_cond(t_voltage V, t_resistivity R)
{
	return std::make_pair(V / R, t_real(1) / R);
}
// ----------------------------------------------------------------------------



// ----------------------------------------------------------------------------
// non-linear component formulas
// ----------------------------------------------------------------------------
/**
 * @see https://en.wikipedia.org/wiki/Boltzmann_constant
 * @see https://en.wikipedia.org/wiki/Shockley_diode_equation
 */
template<class t_temp>
constexpr auto thermal_voltage(t_temp T)
{
	constexpr const auto k_B = boost::units::si::constants::codata::k_B;
	constexpr const auto e = boost::units::si::constants::codata::e;

	return k_B * T / e;
}


/**
 * current-voltage equation for a diode
 * @see https://en.wikipedia.org/wiki/Shockley_diode_equation
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr t_current diode_current(t_voltage V, t_temp T, t_current I_S, t_real n = 2.)
{
	const t_voltage V_T = thermal_voltage(T);
	//std::cout << V_T / boost::units::si::volts << std::endl;

	return I_S * (std::exp(V / (n * V_T)) - t_real(1));
}


/**
 * diode_current differentiated for voltage
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr auto diode_current_diff(t_voltage V, t_temp T, t_current I_S, t_real n = 2.)
{
	const t_voltage V_T = thermal_voltage(T);
	//std::cout << V_T / boost::units::si::volts << std::endl;

	return I_S * std::exp(V / (n * V_T)) / (n * V_T);
}


/**
 * taylor expansion to linear order of the diode current
 * returns the constant current and the linear conductivity
 * I(V0) = I(V0) + I'(V0)*(V - V0) + ... = I(V0) - I'(V0)*V0 + I'(V0)*V
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr auto diode_current_cond(t_voltage V0, t_temp T, t_current I_S, t_real n = 2.)
{
	t_current I0 = diode_current(V0, T, I_S, n);
	auto I0_diff = diode_current_diff(V0, T, I_S, n);

	return std::make_pair(I0 - I0_diff*V0, I0_diff /* *V */);
}


/**
 * transistor collector current
 * @see https://en.wikipedia.org/wiki/Bipolar_junction_transistor#Ebers%E2%80%93Moll_model
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr t_current transistor_collector_current(t_voltage V_BC, t_voltage V_BE,
	t_temp T, t_current I_S, t_real beta_R = 2.)
{
	t_current I_R = diode_current(V_BC, T, I_S, t_real(1.));
	t_current I_F = diode_current(V_BE, T, I_S, t_real(1.));

	return I_F - I_R * (1. + 1./beta_R);
}


/**
 * transistor base current
 * @see https://en.wikipedia.org/wiki/Bipolar_junction_transistor#Ebers%E2%80%93Moll_model
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr t_current transistor_base_current(t_voltage V_BC, t_voltage V_BE,
	t_temp T, t_current I_S, t_real beta_R = 2., t_real beta_F = 100.)
{
	t_current I_R = diode_current(V_BC, T, I_S, t_real(1.));
	t_current I_F = diode_current(V_BE, T, I_S, t_real(1.));

	return I_R/beta_R + I_F/beta_F;
}


/**
 * transistor collector current differentiated for V_BC
 * @see https://en.wikipedia.org/wiki/Bipolar_junction_transistor#Ebers%E2%80%93Moll_model
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr auto transistor_collector_current_diff_BC(t_voltage V_BC,
	t_temp T, t_current I_S, t_real beta_R = 2.)
{
	auto I_R_diff = diode_current_diff(V_BC, T, I_S, t_real(1.));
	return - I_R_diff * (1. + 1./beta_R);
}


/**
 * transistor collector current differentiated for V_BE
 * @see https://en.wikipedia.org/wiki/Bipolar_junction_transistor#Ebers%E2%80%93Moll_model
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr auto transistor_collector_current_diff_BE(t_voltage V_BE, t_temp T, t_current I_S)
{
	auto I_F_diff = diode_current_diff(V_BE, T, I_S, t_real(1.));
	return I_F_diff;
}


/**
 * transistor base current differentiated for V_BC
 * @see https://en.wikipedia.org/wiki/Bipolar_junction_transistor#Ebers%E2%80%93Moll_model
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr auto transistor_base_current_diff_BC(t_voltage V_BC,
	t_temp T, t_current I_S, t_real beta_R = 2.)
{
	auto I_R_diff = diode_current_diff(V_BC, T, I_S, t_real(1.));
	return I_R_diff / beta_R;
}


/**
 * transistor base current differentiated for V_BE
 * @see https://en.wikipedia.org/wiki/Bipolar_junction_transistor#Ebers%E2%80%93Moll_model
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr auto transistor_base_current_diff_BE(t_voltage V_BE,
	t_temp T, t_current I_S, t_real beta_F = 100.)
{
	auto I_F_diff = diode_current_diff(V_BE, T, I_S, t_real(1.));
	return I_F_diff / beta_F;
}


/**
 * taylor expansion to linear order of the transistor collector current
 * returns the constant current and the linear conductivity
 * I(V0) = I(V0) + I'(V0)*(V - V0) + ... = I(V0) - I'(V0)*V0 + I'(V0)*V
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr auto transistor_collector_current_cond(t_voltage V0_BC, t_voltage V0_BE,
	t_temp T, t_current I_S, t_real beta_R = 2.)
{
	t_current I0 = transistor_collector_current(V0_BC, V0_BE, T, I_S, beta_R);
	auto I0_diff_BC = transistor_collector_current_diff_BC(V0_BC, T, I_S, beta_R);
	auto I0_diff_BE = transistor_collector_current_diff_BE(V0_BE, T, I_S);

	return std::make_tuple(I0 - I0_diff_BE*V0_BE - I0_diff_BC*V0_BC, I0_diff_BC /** V_BC*/, I0_diff_BE /** V_BE*/);
}


/**
 * taylor expansion to linear order of the transistor base current current
 * returns the constant current and the linear conductivity
 * I(V0) = I(V0) + I'(V0)*(V - V0) + ... = I(V0) - I'(V0)*V0 + I'(V0)*V
 */
template<class t_voltage, class t_temp, class t_current, class t_real = double>
constexpr auto transistor_base_current_cond(t_voltage V0_BC, t_voltage V0_BE,
  t_temp T, t_current I_S, t_real beta_R = 2., t_real beta_F = 100.)
{
	t_current I0 = transistor_base_current(V0_BC, V0_BE, T, I_S, beta_R, beta_F);
	auto I0_diff_BC = transistor_base_current_diff_BC(V0_BC, T, I_S, beta_R);
	auto I0_diff_BE = transistor_base_current_diff_BE(V0_BE, T, I_S, beta_F);

	return std::make_tuple(I0 - I0_diff_BE*V0_BE - I0_diff_BC*V0_BC, I0_diff_BC /** V_BC*/, I0_diff_BE /** V_BE*/);
}


/**
 * limits voltage jumps in iteration
 */
template<class t_voltage, class t_real = double>
t_voltage clamp_diode_V_step(t_voltage V_old, t_voltage V_new,
	t_voltage max_V_step = 0.1 * boost::units::si::volts)
{
	if(V_new - V_old > max_V_step)
		V_new = V_old + max_V_step;
	else if(V_new - V_old < -max_V_step)
		V_new = V_old - max_V_step;
	return V_new;
}
// ----------------------------------------------------------------------------


// ----------------------------------------------------------------------------
// helper functions
// ----------------------------------------------------------------------------
template<class t_mat>
void print_col_vec(const t_mat& vec, const std::string& var_name = "", std::ostream& ostr = std::cout)
{
	using t_size = decltype(vec.size1());

	if(var_name != "")
		ostr << var_name << " = ";

	for(t_size i = 0; i < vec.size1(); ++i)
		ostr << vec(i, 0) << " ";
	ostr << std::endl;
}


template<class t_mat>
void print_mat(const t_mat& mat, const std::string& var_name = "", std::ostream& ostr = std::cout)
{
	using t_size = decltype(mat.size1());

	if(var_name != "")
		ostr << var_name << " =\n";

	for(t_size i = 0; i < mat.size1(); ++i)
	{
		for(t_size j = 0; j < mat.size2(); ++j)
		{
			ostr << std::setw(10) << std::left << mat(i, j);
			if(j + 1 < mat.size2())
				ostr << " ";
		}

		if(i + 1 < mat.size1())
			ostr << "\n";
	}

	ostr << std::endl;
}
// ----------------------------------------------------------------------------



using t_size = std::size_t;
using t_real = double;
using t_mat = m::MatrixDyn<t_real, t_size>;



// led circuit
//
// example circuit (see: https://en.wikipedia.org/wiki/LED_circuit):
//
//  -- +B- --- R -- (node 1) -- LED --
// |                                  |
//  ------------ (node 0) ------------
//
void circuit1()
{
	// battery
	auto V_B = 9. * boost::units::si::volts;
	auto R_B = 50. / 1000. * boost::units::si::ohms;
	auto [ B_curr0, B_cond ] = battery_current_cond(V_B, R_B);

	// resistor
	auto R = 1000. * boost::units::si::ohms;
	auto [ R_curr0, R_cond ] = resistor_current_cond(R);

	// led
	auto T = 300. * boost::units::si::kelvins;
	auto I_S = 1e-18 * boost::units::si::amperes;
	//auto V = 2. * boost::units::si::volts;
	//auto I = diode_current(V, T, I_S);
	auto V_LED = 2. * boost::units::si::volts;  // initial guess
	auto [ LED_curr0, LED_cond ] = diode_current_cond(V_LED, T, I_S);
	//std::cout << I / boost::units::si::amperes << std::endl;
	//std::cout << (LED_curr0 + LED_cond * V) / boost::units::si::amperes << std::endl;

	// kirchhoff's current law: cond_mat * voltages = I0
	const t_real eps = 0.01;
	const t_size max_iters = 64;
	for(t_size iter = 0; iter < max_iters; ++iter)
	{
		std::cout << "Iteration " << iter << std::endl;

		// conductivity matrix between the nodes
		t_mat cond_mat(2, 2);
		cond_mat(0, 0) = (B_cond + LED_cond) * boost::units::si::ohms;
		cond_mat(0, 1) = cond_mat(1, 0) = - LED_cond * boost::units::si::ohms;
		cond_mat(1, 1) = (R_cond + LED_cond) * boost::units::si::ohms;

		// current offsets for each node
		t_mat I0(2, 1);
		I0(0, 0) = (B_curr0 - LED_curr0) / boost::units::si::ampere;
		I0(1, 0) = LED_curr0 / boost::units::si::ampere;

		print_mat(cond_mat, "M");
		print_col_vec(I0, "I0");

		// solve system for the voltages
		t_mat cond_mat_inv = cond_mat.inverse();
		if(cond_mat_inv.size1() != cond_mat.size1() || cond_mat_inv.size2() != cond_mat.size2())
		{
			std::cerr << "Error: Could not inverse conductivity matrix." << std::endl;
			break;
		}

		t_mat voltages = cond_mat_inv * I0;
		print_col_vec(voltages, "V");

		// update guess
		auto V_LED_new = (voltages(0, 0) - voltages(1, 0)) * boost::units::si::volts;
		if(std::abs((V_LED_new - V_LED) / boost::units::si::volts) < eps)
			break;
		V_LED = V_LED_new;
		std::tie(LED_curr0, LED_cond) = diode_current_cond(V_LED, T, I_S);

		std::cout << std::endl;
	}
}



// charging capacitor
//
//  -- +B- ------ R ---- (node 1) ------
// |                                    |
//  - (node 0) -- LED -- (node 2) -- C -
//
void circuit2()
{
	const t_real eps = 1e-6;
	const auto delta_t = 1e-3 * boost::units::si::seconds;
	const t_size max_iters = 64;
	const t_size max_time_steps = 64;

	// battery
	auto V_B = 9. * boost::units::si::volts;
	auto R_B = 50. / 1000. * boost::units::si::ohms;
	auto [ B_curr0, B_cond ] = battery_current_cond(V_B, R_B);

	// resistor
	auto R = 1000. * boost::units::si::ohms;
	auto [ R_curr0, R_cond ] = resistor_current_cond(R);

	// capacitor
	auto C = 10e-6 * boost::units::si::farads;
	auto V_C = 0. * boost::units::si::volts;
	auto I_C = 0. * boost::units::si::amperes;
	auto [ C_curr0, C_cond ] = capacitor_current_cond(C, delta_t, V_C, I_C, 0);

	// led
	auto T = 300. * boost::units::si::kelvins;
	auto I_S = 1e-18 * boost::units::si::amperes;
	auto V_LED = 2. * boost::units::si::volts;  // initial guess
	auto [ LED_curr0, LED_cond ] = diode_current_cond(V_LED, T, I_S);

	std::ofstream ofstr("circuit2_C.dat");
	ofstr << "# "
		<< std::setw( 8) << std::left << "t/s" << " "
		<< std::setw(10) << std::left << "U/V" << " "
		<< std::setw(10) << std::left << "I/A" << "\n";

	t_mat voltages(3, 1);
	voltages(0, 0) = voltages(1, 0) = voltages(2, 0) = 0.;

	auto t = 0. * boost::units::si::seconds;
	for(t_size time_step = 0; time_step < max_time_steps; ++time_step)
	{
		t += delta_t;
		std::cout << "Time step " << time_step
			<< ", total time: " << t << std::endl;

		for(t_size iter = 0; iter < max_iters; ++iter)
		{
			// conductivity matrix between the nodes
			t_mat cond_mat = m::zero<t_mat, t_size>(3, 3);
			cond_mat(0, 0) = (B_cond + LED_cond) * boost::units::si::ohms;
			cond_mat(0, 1) = cond_mat(1, 0) = 0.;
			cond_mat(0, 2) = cond_mat(2, 0) = - LED_cond * boost::units::si::ohms;
			cond_mat(1, 1) = (R_cond + C_cond) * boost::units::si::ohms;
			cond_mat(1, 2) = cond_mat(2, 1)= - C_cond * boost::units::si::ohms;
			cond_mat(2, 2) = (LED_cond + C_cond) * boost::units::si::ohms;

			// current offsets for each node
			t_mat I0(3, 1);
			I0(0, 0) = (B_curr0 - LED_curr0) / boost::units::si::ampere;
			I0(1, 0) = - C_curr0 / boost::units::si::ampere;
			I0(2, 0) = (LED_curr0 + C_curr0) / boost::units::si::ampere;

			// solve system for the voltages
			t_mat cond_mat_inv = cond_mat.inverse();
			if(cond_mat_inv.size1() != cond_mat.size1() || cond_mat_inv.size2() != cond_mat.size2())
			{
				std::cerr << "Error: Could not inverse conductivity matrix." << std::endl;
				break;
			}

			voltages = cond_mat_inv * I0;

			// update guesses
			bool LED_converged = false;
			auto V_LED_new = (voltages(0, 0) - voltages(2, 0)) * boost::units::si::volts;
			if(std::abs((V_LED_new - V_LED) / boost::units::si::volts) < eps)
				LED_converged = true;
			V_LED = V_LED_new;
			std::tie(LED_curr0, LED_cond) = diode_current_cond(V_LED, T, I_S);
			if(LED_converged)
			{
				std::cout << "Converged after " << (iter + 1) << " iterations." << std::endl;
				print_mat(cond_mat, "M");
				print_col_vec(I0, "I0");
				print_col_vec(voltages, "V");
				break;
			}
		}  // newton iterations

		auto V_C_new = (voltages(2, 0) - voltages(1, 0)) * boost::units::si::volts;
		I_C = capacitor_current(C, delta_t, V_C_new - V_C, I_C, time_step);
		std::tie(C_curr0, C_cond) = capacitor_current_cond(C, delta_t, V_C_new, I_C, time_step + 1);
		V_C = V_C_new;
		//V_C = C_curr0 / C_cond;
		//I_C = C_curr0;
		std::cout << "V_C = " << t_real(V_C / boost::units::si::volts)
			<< " V, I_C = " << I_C << std::endl;

		ofstr
			<< std::setw(10) << std::left << t_real(t / boost::units::si::seconds) << " "
			<< std::setw(10) << std::left << t_real(V_C / boost::units::si::volts) << " "
			<< std::setw(10) << std::left << t_real(I_C / boost::units::si::amperes)
			<< std::endl;

		std::cout << std::endl;
	}  // time steps
}



// lc oscillator
//
//  --------------
// C              L
//  -- (node 0) --
//
void circuit3()
{
	//const t_real eps = 1e-6;
	const auto delta_t = 5e-5 * boost::units::si::seconds;
	const t_size max_iters = 1;
	const t_size start_time_step = 0;
	const t_size max_time_steps = 64;

	// capacitor
	auto C = 10e-6 * boost::units::si::farads;
	auto V_C = 2. * boost::units::si::volts;
	auto I_C = 0. * boost::units::si::amperes;
	auto [ C_curr0, C_cond ] = capacitor_current_cond(C, delta_t, V_C, I_C, start_time_step);

	// inductor
	auto L = 10e-3 * boost::units::si::henrys;
	auto V_L = V_C;
	auto I_L = -I_C;
	auto [ L_curr0, L_cond ] = inductor_current_cond(L, delta_t, V_L, I_L, start_time_step);

	// expected frequency, see: https://en.wikipedia.org/wiki/LC_circuit
	std::cout << "f = " << (1. / boost::units::sqrt(L * C) / 2. / m::pi<t_real>) << ".\n" << std::endl;

	std::ofstream ofstr("circuit3_LC.dat");
	ofstr << "# "
		<< std::setw( 8) << std::left << "t/s" << " "
		<< std::setw(10) << std::left << "U_C/V" << " "
		<< std::setw(10) << std::left << "I_C/A" << " "
		<< std::setw(10) << std::left << "U_L/V" << " "
		<< std::setw(10) << std::left << "I_L/A" << "\n";

	t_mat voltages(1, 1);
	voltages(0, 0) = 0.;

	auto t = 0. * boost::units::si::seconds;
	for(t_size time_step = 0; time_step < max_time_steps; ++time_step)
	{
		t += delta_t;
		std::cout << "Time step " << time_step
			<< ", total time: " << t << std::endl;

		for(t_size iter = 0; iter < max_iters; ++iter)
		{
			// conductivity matrix between the nodes
			t_mat cond_mat(1, 1);
			cond_mat(0, 0) = (L_cond + C_cond) * boost::units::si::ohms;

			// current offsets for each node
			t_mat I0(1, 1);
			I0(0, 0) = (C_curr0 - L_curr0) / boost::units::si::ampere;

			// solve system for the voltages
			t_mat cond_mat_inv = cond_mat.inverse();
			if(cond_mat_inv.size1() != cond_mat.size1() || cond_mat_inv.size2() != cond_mat.size2())
			{
				std::cerr << "Error: Could not inverse conductivity matrix." << std::endl;
				break;
			}

			voltages = cond_mat_inv * I0;
		}  // newton iterations

		auto V_C_new = voltages(0, 0) * boost::units::si::volts;
		I_C = capacitor_current(C, delta_t, V_C_new - V_C, I_C, time_step + start_time_step);
		std::tie(C_curr0, C_cond) = capacitor_current_cond(C, delta_t, V_C_new, I_C, time_step + start_time_step + 1);
		V_C = V_C_new;

		//auto V_L_new = V_C;
		auto V_L_new = voltages(0, 0) * boost::units::si::volts;
		I_L = inductor_current(L, delta_t, V_L_new, V_L, I_L, time_step + start_time_step);
		std::tie(L_curr0, L_cond) = inductor_current_cond(L, delta_t, V_L_new, I_L, time_step + start_time_step + 1);
		V_L = V_L_new;

		std::cout
			<< "V_C = " << t_real(V_C / boost::units::si::volts)
			<< " V, I_C = " << I_C
			<< "; V_L = " << t_real(V_L / boost::units::si::volts)
			<< " V, I_L = " << I_L << std::endl;

		ofstr
			<< std::setw(10) << std::left << t_real(t / boost::units::si::seconds) << " "
			<< std::setw(10) << std::left << t_real(V_C / boost::units::si::volts) << " "
			<< std::setw(10) << std::left << t_real(I_C / boost::units::si::amperes) << " "
			<< std::setw(10) << std::left << t_real(V_L / boost::units::si::volts) << " "
			<< std::setw(10) << std::left << t_real(I_L / boost::units::si::amperes)
			<< std::endl;

		std::cout << std::endl;
	}  // time steps
}



// damped rlc oscillator
//
//  -- R -- (node 1) --
// C                   L
//  ---- (node 0) -----
//
//
void circuit4()
{
	//const t_real eps = 1e-6;
	const auto delta_t = 5e-5 * boost::units::si::seconds;
	const t_size max_iters = 1;
	const t_size start_time_step = 0;
	const t_size max_time_steps = 64;

	// capacitor
	auto C = 10e-6 * boost::units::si::farads;
	auto V_C = 2. * boost::units::si::volts;
	auto I_C = 0. * boost::units::si::amperes;
	auto [ C_curr0, C_cond ] = capacitor_current_cond(C, delta_t, V_C, I_C, start_time_step);

	// inductor
	auto L = 10e-3 * boost::units::si::henrys;
	auto V_L = V_C;
	auto I_L = -I_C;
	auto [ L_curr0, L_cond ] = inductor_current_cond(L, delta_t, V_L, I_L, start_time_step);

	// resistor
	auto R = 5. * boost::units::si::ohms;
	auto [ R_curr0, R_cond ] = resistor_current_cond(R);

	// expected frequency, see: https://en.wikipedia.org/wiki/RLC_circuit
	std::cout << "f0 = " << (1. / boost::units::sqrt(L * C) / 2. / m::pi<t_real>) << ".\n" << std::endl;

	std::ofstream ofstr("circuit4_RLC.dat");
	ofstr << "# "
		<< std::setw( 8) << std::left << "t/s" << " "
		<< std::setw(10) << std::left << "U_C/V" << " "
		<< std::setw(10) << std::left << "I_C/A" << " "
		<< std::setw(10) << std::left << "U_L/V" << " "
		<< std::setw(10) << std::left << "I_L/A" << "\n";

	t_mat voltages = m::zero<t_mat, t_size>(2, 1);

	auto t = 0. * boost::units::si::seconds;
	for(t_size time_step = 0; time_step < max_time_steps; ++time_step)
	{
		t += delta_t;
		std::cout << "Time step " << time_step
			<< ", total time: " << t << std::endl;

		for(t_size iter = 0; iter < max_iters; ++iter)
		{
			// conductivity matrix between the nodes
			t_mat cond_mat(2, 2);
			cond_mat(0, 0) = (L_cond + C_cond) * boost::units::si::ohms;
			cond_mat(1, 1) = (L_cond + R_cond) * boost::units::si::ohms;
			cond_mat(0, 1) = cond_mat(1, 0) = - L_cond * boost::units::si::ohms;

			// current offsets for each node
			t_mat I0(2, 1);
			I0(0, 0) = (C_curr0 - L_curr0) / boost::units::si::ampere;
			I0(1, 0) = (L_curr0 - R_curr0) / boost::units::si::ampere;

			// solve system for the voltages
			t_mat cond_mat_inv = cond_mat.inverse();
			if(cond_mat_inv.size1() != cond_mat.size1() || cond_mat_inv.size2() != cond_mat.size2())
			{
				std::cerr << "Error: Could not inverse conductivity matrix." << std::endl;
				break;
			}

			voltages = cond_mat_inv * I0;
		}  // newton iterations

		auto V_C_new = voltages(0, 0) * boost::units::si::volts;
		I_C = capacitor_current(C, delta_t, V_C_new - V_C, I_C, time_step + start_time_step);
		std::tie(C_curr0, C_cond) = capacitor_current_cond(C, delta_t, V_C_new, I_C, time_step + start_time_step + 1);
		V_C = V_C_new;

		//auto V_L_new = V_C;
		auto V_L_new = (voltages(0, 0) - voltages(1, 0)) * boost::units::si::volts;
		I_L = inductor_current(L, delta_t, V_L_new, V_L, I_L, time_step + start_time_step);
		std::tie(L_curr0, L_cond) = inductor_current_cond(L, delta_t, V_L_new, I_L, time_step + start_time_step + 1);
		V_L = V_L_new;

		std::cout
			<< "V_C = " << t_real(V_C / boost::units::si::volts)
			<< " V, I_C = " << I_C
			<< "; V_L = " << t_real(V_L / boost::units::si::volts)
			<< " V, I_L = " << I_L << std::endl;

		ofstr
			<< std::setw(10) << std::left << t_real(t / boost::units::si::seconds) << " "
			<< std::setw(10) << std::left << t_real(V_C / boost::units::si::volts) << " "
			<< std::setw(10) << std::left << t_real(I_C / boost::units::si::amperes) << " "
			<< std::setw(10) << std::left << t_real(V_L / boost::units::si::volts) << " "
			<< std::setw(10) << std::left << t_real(I_L / boost::units::si::amperes)
			<< std::endl;

		std::cout << std::endl;
	}  // time steps
}



// transistor switch
//
//  --(n0)-----
// |   |       R2
// |   |       |
// |   |      (n2)
// +   R1      |
// B   |      LED
// -   |       |
// |   (n1)   (n3)
// |   |       |
// |   |       C
// |   ----- B-| T
// |           E
//  -----------
//
void circuit5()
{
	auto T = 300. * boost::units::si::kelvins;

	// battery B
	auto V_B = 9. * boost::units::si::volts;
	auto R_B = 50. / 1000. * boost::units::si::ohms;
	auto [ B_curr0, B_cond ] = battery_current_cond(V_B, R_B);

	// resistors R1 and R2
	auto R1 = 10000. * boost::units::si::ohms;
	auto [ R1_curr0, R1_cond ] = resistor_current_cond(R1);
	auto R2 = 1000. * boost::units::si::ohms;
	auto [ R2_curr0, R2_cond ] = resistor_current_cond(R2);

	// led
	auto I_S = 1e-18 * boost::units::si::amperes;
	auto V_LED = 2. * boost::units::si::volts;  // initial guess
	auto [ LED_curr0, LED_cond ] = diode_current_cond(V_LED, T, I_S);

	// transistor T
	t_real beta_R = 0.4, beta_F = 400.;
	auto I_S_BC = 7e-15 * boost::units::si::amperes;
	auto V_BC = 0.4 * boost::units::si::volts;  // initial guess
	auto V_BE = 0.4 * boost::units::si::volts;  // initial guess
	auto [ T_base_curr0, T_base_cond_BC, T_base_cond_BE ] = transistor_base_current_cond(
		V_BC, V_BE, T, I_S_BC, beta_R, beta_F);
	auto [ T_coll_curr0, T_coll_cond_BC, T_coll_cond_BE ] = transistor_collector_current_cond(
		V_BC, V_BE, T, I_S_BC, beta_R);

	const t_real eps = 1e-6;;
	const t_size max_iters = 64;
	for(t_size iter = 0; iter < max_iters; ++iter)
	{
		std::cout << "Iteration " << iter << std::endl;

		// conductivity matrix between the nodes
		t_mat cond_mat = m::zero<t_mat, t_size>(4, 4);
		cond_mat(0, 0) = (B_cond + R1_cond + R2_cond) * boost::units::si::ohms;
		cond_mat(0, 1) = cond_mat(1, 0) = - R1_cond * boost::units::si::ohms;
		cond_mat(0, 2) = cond_mat(2, 0) = - R2_cond * boost::units::si::ohms;
		cond_mat(1, 1) = (R1_cond + T_base_cond_BE + T_base_cond_BC) * boost::units::si::ohms;
		cond_mat(1, 3) = - T_base_cond_BC * boost::units::si::ohms;
		cond_mat(2, 2) = (R2_cond + LED_cond) * boost::units::si::ohms;
		cond_mat(2, 3) = cond_mat(3, 2) = - LED_cond * boost::units::si::ohms;
		cond_mat(3, 1) = (T_coll_cond_BE + T_coll_cond_BC) * boost::units::si::ohms;
		cond_mat(3, 3) = (LED_cond - T_coll_cond_BC) * boost::units::si::ohms;

		// current offsets for each node
		t_mat I0(4, 1);
		I0(0, 0) = B_curr0 / boost::units::si::ampere;
		I0(1, 0) = - T_base_curr0 / boost::units::si::ampere;
		I0(2, 0) = - LED_curr0 / boost::units::si::ampere;
		I0(3, 0) = (LED_curr0 - T_coll_curr0) / boost::units::si::ampere;

		print_mat(cond_mat, "M");
		print_col_vec(I0, "I0");

		// solve system for the voltages
		t_mat cond_mat_inv = cond_mat.inverse();
		if(cond_mat_inv.size1() != cond_mat.size1() || cond_mat_inv.size2() != cond_mat.size2())
		{
			std::cerr << "Error: Could not inverse conductivity matrix." << std::endl;
			break;
		}

		t_mat voltages = cond_mat_inv * I0;
		print_col_vec(voltages, "V");

		// update guesses
		bool LED_OK = false;
		auto V_LED_new = clamp_diode_V_step(V_LED, (voltages(2, 0) - voltages(3, 0)) * boost::units::si::volts);
		if(std::abs((V_LED_new - V_LED) / boost::units::si::volts) < eps)
			LED_OK = true;
		V_LED = V_LED_new;
		std::tie(LED_curr0, LED_cond) = diode_current_cond(V_LED, T, I_S);

		bool T_BC_OK = false, T_BE_OK = false;
		auto V_BC_new = clamp_diode_V_step(V_BC, (voltages(1, 0) - voltages(3, 0)) * boost::units::si::volts);
		auto V_BE_new = clamp_diode_V_step(V_BE, (voltages(1, 0) - 0.) * boost::units::si::volts);
		if(std::abs((V_BC_new - V_BC) / boost::units::si::volts) < eps)
			T_BC_OK = true;
		if(std::abs((V_BE_new - V_BE) / boost::units::si::volts) < eps)
			T_BE_OK = true;
		V_BC = V_BC_new;
		V_BE = V_BE_new;
		std::tie(T_base_curr0, T_base_cond_BC, T_base_cond_BE) = transistor_base_current_cond(
		V_BC, V_BE, T, I_S_BC, beta_R, beta_F);
		std::tie(T_coll_curr0, T_coll_cond_BC, T_coll_cond_BE) = transistor_collector_current_cond(
			V_BC, V_BE, T, I_S_BC, beta_R);

		if(LED_OK && T_BC_OK && T_BE_OK)
			break;

		std::cout << std::endl;
	}
}



int main()
{
	std::cout.precision(6);

	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << "Circuit 1" << std::endl;
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	circuit1();
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << std::endl;

	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << "Circuit 2" << std::endl;
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	circuit2();
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << std::endl;

	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << "Circuit 3" << std::endl;
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	circuit3();
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << std::endl;

	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << "Circuit 4" << std::endl;
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	circuit4();
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << std::endl;

	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << "Circuit 5" << std::endl;
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	circuit5();
	std::cout << "--------------------------------------------------------------------------------" << std::endl;
	std::cout << std::endl;

	return 0;
}
