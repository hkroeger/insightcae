#ifndef INSIGHT_TEST_PDL_DELETE_H
#define INSIGHT_TEST_PDL_DELETE_H

#include "base/parameterset.h"
#include "base/parameters.h"
#include "base/supplementedinputdata.h"

#include "test_pdl_delete_pdl.h"

namespace insight {


// parameter sets for testing the PDL statements "path = delete" and "path = default ..."


class PDLDeleteBase
{
public:
#include TEST_PDL_DELETE_PDL_PDLDeleteBase
/*
PARAMETERSET>>>

mesh = set {
 nlayer = int 4 "number of layers"
 tlayer = double 0.5 "layer thickness"
 lmin = int 2 "minimum level"
} "mesh settings"

L = double 1.0 "length"
keep = double 2.0 "a parameter, which is not deleted"
flag = bool false "a boolean"
choice = selection (one two three) one "a selection"
dir = vector (1 0 0) "a vector"
label = string "a" "a string"

<<<PARAMETERSET
*/
};



class PDLDeleteDerived
    : public PDLDeleteBase
{
public:
#include TEST_PDL_DELETE_PDL_PDLDeleteDerived
/*
PARAMETERSET>>>

inherits PDLDeleteBase::Parameters

// executed after the modifications of the inherited parameters: overrides mesh/lmin
addTo_makeDefault { p.setInt("mesh/lmin", 6); }

keep = default 5.0
mesh/lmin = default int 3
flag = default yes
choice = default two
dir = default (0 1 0)
label = default "b c"
mesh/nlayer = delete
mesh/tlayer = delete double 0.4
L = delete
own = double 3.0 "parameter of the derived set"

<<<PARAMETERSET
*/
};



// second level: the deletions of the intermediate class are inherited
class PDLDeleteDerived2
    : public PDLDeleteDerived
{
public:
#include TEST_PDL_DELETE_PDL_PDLDeleteDerived2
/*
PARAMETERSET>>>

inherits PDLDeleteDerived::Parameters

mesh = set {
 extra = int 1 "added to the inherited subset"
} "mesh settings"

<<<PARAMETERSET
*/
};


}

#endif
