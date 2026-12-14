/*
 * This files is a part of gerbv.
 *
 *   Copyright (C) 2000-2002 Stefan Petersen (spe@stacken.kth.se)
 *
 * $Id$
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see
 * <https://www.gnu.org/licenses/>.
 */

/** \file amacro.c
    \brief Aperture macro parsing functions
    \ingroup libgerbv
*/

#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>

#include <array>
#include <cstddef>

#include <iostream>
#include <print>

#include "gerbv.h"
#include "gerb_file.h"
#include "amacro.h"

/*
 * Allocates a new amacro structure
 */
static gerbv_amacro_t *
new_amacro(void)
{
    /* gerbv_amacro_t holds a std::string; value-initialization gives
     * the same zeroed state the old malloc+memset produced. */
    gerbv_amacro_t *amacro = new gerbv_amacro_t();

    return amacro;
} /* new_amacro */


/*
 * Defines precedence of operators used in aperture macros
 */
static int
math_op_prec(gerbv_opcodes_t math_op)
{
    switch (math_op) {
    case GERBV_OPCODE_ADD:
    case GERBV_OPCODE_SUB:
	return 1;
    case GERBV_OPCODE_MUL:
    case GERBV_OPCODE_DIV:
	return 2;
    default:
	;
    }

    return 0;
} /* math_op_prec */


/*
 * Operations on the operator stack. The operator stack is used in the
 * "shunting yard algorithm" to achieve precedence.
 * Aperture macros has a very limited set of operators and matching precedence,
 * so it is solved by a small array and an index to that array.
 */
struct MathOpStack {
    static constexpr std::size_t capacity = 2;
    /* Value-init == all GERBV_OPCODE_NOP (NOP == 0). */
    std::array<gerbv_opcodes_t, capacity> ops{};
    std::size_t idx = 0;

    bool empty() const { return idx == 0; }
    gerbv_opcodes_t top() const { return idx > 0 ? ops[idx - 1] : GERBV_OPCODE_NOP; }
    void push(gerbv_opcodes_t op) { ops[idx++] = op; }
    gerbv_opcodes_t pop() { return ops[--idx]; }
};


/*
 * Parses the definition of an aperture macro
 */
gerbv_amacro_t *
parse_aperture_macro(gerb_file_t *fd)
{
    gerbv_amacro_t *amacro;
    int primitive = 0, c, found_primitive = 0;
    MathOpStack math_ops;
    int comma = 0; /* Just read an operator (one of '*+X/) */
    int neg = 0; /* negative numbers succeding , */
    unsigned char continueLoop = 1;
    int equate = 0;

    amacro = new_amacro();

    /*
     * Get macroname
     */
    amacro->name = fd->get_string('*');
    c = fd->get();	/* skip '*' */
    if (c == EOF) {
	continueLoop = 0;
    }
    
    /*
     * Since I'm lazy I have a dummy head. Therefore the first 
     * instruction in all programs will be NOP.
     */
    amacro->program.emplace_back();
    
    while(continueLoop) {
	
	c = fd->get();
	switch (c) {
	case '$':
	    if (found_primitive) {
		amacro->program.emplace_back();
		amacro->program.back().opcode = GERBV_OPCODE_PPUSH;
		amacro->nuf_push++;
		amacro->program.back().data = fd->read_int(nullptr);
		comma = 0;
	    } else {
		equate = fd->read_int(nullptr);
	    }
	    break;
	case '*':
	    while (!math_ops.empty()) {
		amacro->program.emplace_back();
		amacro->program.back().opcode = math_ops.pop();
	    }
	    /*
	     * Check is due to some gerber files has spurious empty lines.
	     * (EagleCad of course).
	     */
	    if (found_primitive) {
		amacro->program.emplace_back();
		if (equate) {
		    amacro->program.back().opcode = GERBV_OPCODE_PPOP;
		    amacro->program.back().data = equate;
		} else {
		    amacro->program.back().opcode = GERBV_OPCODE_PRIM;
		    amacro->program.back().data = primitive;
		}
		equate = 0;
		primitive = 0;
		found_primitive = 0;
	    }
	    break;
	case '=':
	    if (equate) {
		found_primitive = 1;
	    }
	    break;
	case ',':
	    if (!found_primitive) {
		found_primitive = 1;
		break;
	    }
	    while (!math_ops.empty()) {
		amacro->program.emplace_back();
		amacro->program.back().opcode = math_ops.pop();
	    }
	    comma = 1;
	    break;
	case '+':
	    while (!math_ops.empty() &&
		   (math_op_prec(math_ops.top()) >= math_op_prec(GERBV_OPCODE_ADD))) {
		amacro->program.emplace_back();
		amacro->program.back().opcode = math_ops.pop();
	    }
	    math_ops.push(GERBV_OPCODE_ADD);
	    comma = 1;
	    break;
	case '-':
	    if (comma) {
		neg = 1;
		comma = 0;
		break;
	    }
	    while (!math_ops.empty() &&
		  (math_op_prec(math_ops.top()) >= math_op_prec(GERBV_OPCODE_SUB))) {
		amacro->program.emplace_back();
		amacro->program.back().opcode = math_ops.pop();
	    }
	    math_ops.push(GERBV_OPCODE_SUB);
	    break;
	case '/':
	    while (!math_ops.empty()  &&
		   (math_op_prec(math_ops.top()) >= math_op_prec(GERBV_OPCODE_DIV))) {
		amacro->program.emplace_back();
		amacro->program.back().opcode = math_ops.pop();
	    }
	    math_ops.push(GERBV_OPCODE_DIV);
	    comma = 1;
	    break;
	case 'X':
	case 'x':
	    while (!math_ops.empty() &&
		   (math_op_prec(math_ops.top()) >= math_op_prec(GERBV_OPCODE_MUL))) {
		amacro->program.emplace_back();
		amacro->program.back().opcode = math_ops.pop();
	    }
	    math_ops.push(GERBV_OPCODE_MUL);
	    comma = 1;
	    break;
	case '0':
	    /*
	     * Comments in aperture macros are a definition starting with
	     * zero and ends with a '*'
	     */
	    if (!found_primitive && (primitive == 0)) {
		/* Comment continues 'til next *, just throw it away */
		(void)fd->get_string('*');
		c = fd->get(); /* Read the '*' */
		break;
	    }
	    [[fallthrough]];
	case '1':
	case '2':
	case '3':
	case '4':
	case '5':
	case '6':
	case '7':
	case '8':
	case '9':
	case '.':
	    /* 
	     * First number in an aperture macro describes the primitive
	     * as a numerical value
	     */
	    if (!found_primitive) {
		/* Guard against signed overflow on absurd digit strings;
		 * the VM rejects unknown primitive numbers downstream. */
		if (primitive > (INT_MAX - 9) / 10)
		    primitive = INT_MAX;
		else
		    primitive = (primitive * 10) + (c - '0');
		break;
	    }
	    (void)fd->unget();
	    amacro->program.emplace_back();
	    amacro->program.back().opcode = GERBV_OPCODE_PUSH;
	    amacro->nuf_push++;
	    amacro->program.back().data = static_cast<float>(fd->read_double());
	    if (neg) 
		amacro->program.back().data = -std::get<float>(amacro->program.back().data);
	    neg = 0;
	    comma = 0;
	    break;
	case '%':
	    fd->unget();  /* Must return with % first in string
				 since the main parser needs it */
	    return amacro;
	default :
	    /* Whitespace */
	    break;
	}
	if (c == EOF) {
	    continueLoop = 0;
	}
    }
    delete amacro;
    return nullptr;
}


void 
print_program(gerbv_amacro_t *amacro)
{
    std::println("Macroname [{}] :", amacro->name.c_str());
    for (gerbv_instruction_t &ip : amacro->program) {
	switch(ip.opcode) {
	case GERBV_OPCODE_NOP:
	    std::println(" NOP");
	    break;
	case GERBV_OPCODE_PUSH: 
	    std::println(" PUSH {:.6f}", std::get<float>(ip.data));
	    break;
	case GERBV_OPCODE_PPOP:
	    std::println(" PPOP {}", std::get<int>(ip.data));
	    break;
	case GERBV_OPCODE_PPUSH:
	    std::println(" PPUSH {}", std::get<int>(ip.data));
	    break;
	case GERBV_OPCODE_ADD:
	    std::println(" ADD");
	    break;
	case GERBV_OPCODE_SUB:
	    std::println(" SUB");
	    break;
	case GERBV_OPCODE_MUL:
	    std::println(" MUL");
	    break;
	case GERBV_OPCODE_DIV:
	    std::println(" DIV");
	    break;
	case GERBV_OPCODE_PRIM:
	    std::println(" PRIM {}", std::get<int>(ip.data));
	    break;
	default :
	    std::println("  ERROR!");
	    break;
	}
	std::cout.flush();
    }
} /* print_program */
