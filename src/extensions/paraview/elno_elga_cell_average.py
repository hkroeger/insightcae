"""
QuadratureCellAverage – ParaView Plugin
========================================
Mittelt ELNO- und ELGA-Felder (z.B. aus dem MedReader / Code_Aster)
je Zelle und legt das Ergebnis als normales Zell-Array ab.

Hintergrund:
  Der MedReader speichert ELNO/ELGA-Felder im VTK-Quadraturformat:
  die Werte liegen in den FieldData (ein Tupel je Gausspunkt bzw.
  Elementknoten), in den CellData liegt ein verstecktes Offset-Array
  ("ELNO" / "ELGA"), das auf den ersten Wert jeder Zelle zeigt.
  Die Anzahl Werte je Zelle steht im QuadratureSchemeDefinition-
  Dictionary des Offset-Arrays.

Installation:
  Tools → Manage Plugins → Load New → diese Datei auswählen
  Optional: "Auto Load" aktivieren

Danach erscheint der Filter unter:
  Filters → Alphabetical → ELNO/ELGA Cell Average
"""

import re

import numpy as np
from vtkmodules.util import numpy_support
from vtkmodules.util.vtkAlgorithm import VTKPythonAlgorithmBase
from vtkmodules.vtkCommonCore import VTK_DOUBLE
from vtkmodules.vtkCommonDataModel import (
    vtkCompositeDataSet,
    vtkDataSet,
    vtkQuadratureSchemeDefinition,
)

try:
    from paraview.util.vtkAlgorithm import smdomain, smhint, smproperty, smproxy
except ImportError:  # außerhalb von ParaView (z.B. Tests mit reinem VTK)
    class _NoOpDecorators:
        def __getattr__(self, name):
            def factory(*args, **kwargs):
                return lambda f: f
            return factory

    smdomain = smhint = smproperty = smproxy = _NoOpDecorators()


LOG_PREFIX = "[QuadratureCellAverage]"


# ----------------------------------------------------------------------
# Kernfunktion (ohne ParaView-Abhängigkeit, testbar)
# ----------------------------------------------------------------------

def _compile_patterns(patterns, case_sensitive=False):
    flags = 0 if case_sensitive else re.IGNORECASE
    compiled = []
    for raw in patterns.split(","):
        p = raw.strip()
        if p:
            try:
                compiled.append(re.compile(p, flags))
            except re.error as e:
                print(f"{LOG_PREFIX} Ungültiger Pattern '{p}': {e}")
    return compiled


def _points_per_cell_from_dictionary(ds, offsets_array):
    """
    Anzahl Werte je Zelle aus dem QuadratureSchemeDefinition-Dictionary.
    Gibt None zurück, wenn das Dictionary fehlt oder unvollständig ist.
    """
    key = vtkQuadratureSchemeDefinition.DICTIONARY()
    info = offsets_array.GetInformation()
    try:
        if not info.Has(key):
            return None
        ncells = ds.GetNumberOfCells()
        cell_types = np.fromiter(
            (ds.GetCellType(i) for i in range(ncells)), dtype=np.int64, count=ncells
        )
        n = np.zeros(ncells, dtype=np.int64)
        for ct in np.unique(cell_types):
            definition = key.Get(info, int(ct))
            if definition is None:
                return None
            n[cell_types == ct] = definition.GetNumberOfQuadraturePoints()
        return n
    except (AttributeError, TypeError) as e:
        print(f"{LOG_PREFIX} Dictionary nicht lesbar ({e}), nutze Offset-Differenzen.")
        return None


def _points_per_cell_from_offsets(off, ntuples):
    """Fallback: Anzahl Werte je Zelle aus aufeinanderfolgenden Offsets."""
    if len(off) == 0:
        return np.zeros(0, dtype=np.int64)
    return np.diff(np.append(off, ntuples)).astype(np.int64)


def _cell_average(values, off, n):
    """Arithmetisches Mittel der Werte values[off[i] : off[i]+n[i]] je Zelle."""
    ncells = len(off)
    ncomp = values.shape[1]
    result = np.full((ncells, ncomp), np.nan)

    valid = n > 0
    if not np.any(valid):
        return result

    off_v = off[valid]
    n_v = n[valid]
    # Indizes aller Werte, zellweise hintereinander
    starts = np.concatenate(([0], np.cumsum(n_v)[:-1]))
    idx = np.repeat(off_v, n_v) + (np.arange(n_v.sum()) - np.repeat(starts, n_v))
    if idx.max() >= values.shape[0] or idx.min() < 0:
        raise IndexError(
            f"Offsets zeigen über das Datenarray hinaus "
            f"({idx.max()} >= {values.shape[0]})"
        )
    sums = np.add.reduceat(values[idx], starts, axis=0)
    result[valid] = sums / n_v[:, None]
    return result


def average_quadrature_fields(ds, patterns=".*", suffix="", remove=False,
                              case_sensitive=False, field_name=None):
    """
    Mittelt alle passenden ELNO/ELGA-Felder von ds (vtkDataSet) je Zelle
    und fügt sie als Zell-Arrays hinzu. Arbeitet in-place auf ds.
    Ist field_name gesetzt, wird nur dieses Feld gemittelt und
    patterns ignoriert.
    Gibt die Namen der erzeugten Arrays zurück.
    """
    suffix = suffix or ""
    if field_name is not None:
        def selected(name):
            return name == field_name
    else:
        compiled = _compile_patterns(patterns or "", case_sensitive)
        if not compiled:
            print(f"{LOG_PREFIX} Keine gültigen Patterns.")
            return []

        def selected(name):
            return any(p.search(name) for p in compiled)

    fd = ds.GetFieldData()
    cd = ds.GetCellData()
    ncells = ds.GetNumberOfCells()
    offset_key = vtkQuadratureSchemeDefinition.QUADRATURE_OFFSET_ARRAY_NAME()

    created = []
    processed_arrays = []
    used_offsets = set()

    for i in range(fd.GetNumberOfArrays()):
        arr = fd.GetArray(i)  # None für Nicht-Daten-Arrays (z.B. Strings)
        if arr is None or not arr.GetName():
            continue
        info = arr.GetInformation()
        if not info.Has(offset_key):
            continue
        name = arr.GetName()
        if not selected(name):
            continue

        off_name = info.Get(offset_key)
        off_arr = cd.GetArray(off_name)
        if off_arr is None:
            print(f"{LOG_PREFIX} '{name}': Offset-Array '{off_name}' fehlt – übersprungen.")
            continue
        if off_arr.GetNumberOfTuples() != ncells:
            print(f"{LOG_PREFIX} '{name}': {off_arr.GetNumberOfTuples()} Offsets, "
                  f"aber {ncells} Zellen – übersprungen.")
            continue

        off = numpy_support.vtk_to_numpy(off_arr).astype(np.int64).ravel()
        values = numpy_support.vtk_to_numpy(arr).astype(np.float64)
        values = values.reshape(arr.GetNumberOfTuples(), arr.GetNumberOfComponents())

        n = _points_per_cell_from_dictionary(ds, off_arr)
        if n is None:
            n = _points_per_cell_from_offsets(off, values.shape[0])

        try:
            avg = _cell_average(values, off, n)
        except IndexError as e:
            print(f"{LOG_PREFIX} '{name}': {e} – übersprungen.")
            continue

        out_name = name + suffix
        if cd.HasArray(out_name):
            out_name += "_avg"

        out_arr = numpy_support.numpy_to_vtk(avg, deep=1, array_type=VTK_DOUBLE)
        out_arr.SetName(out_name)
        for c in range(arr.GetNumberOfComponents()):
            cname = arr.GetComponentName(c)
            if cname:
                out_arr.SetComponentName(c, cname)
        cd.AddArray(out_arr)

        created.append(out_name)
        processed_arrays.append(name)
        used_offsets.add(off_name)
        print(f"{LOG_PREFIX}  + '{out_name}'  ({off_name}, "
              f"{values.shape[1]} Komp., {ncells} Zellen)")

    if remove:
        for name in processed_arrays:
            fd.RemoveArray(name)
        # Offset-Arrays nur entfernen, wenn kein verbliebenes Feld sie braucht
        still_used = set()
        for i in range(fd.GetNumberOfArrays()):
            arr = fd.GetArray(i)
            if arr is not None and arr.GetInformation().Has(offset_key):
                still_used.add(arr.GetInformation().Get(offset_key))
        for off_name in used_offsets - still_used:
            cd.RemoveArray(off_name)

    return created


# ----------------------------------------------------------------------
# ParaView-Filter
# ----------------------------------------------------------------------

@smproxy.filter(name="QuadratureCellAverage", label="ELNO/ELGA Cell Average",
               support_reload=False)
@smhint.xml('<ShowInMenu category="Filters"/>')
@smproperty.input(name="Input", port_index=0)
@smdomain.datatype(dataTypes=["vtkDataObject"], composite_data_supported=True)
@smdomain.xml('<InputArrayDomain name="input_array" attribute_type="field"/>')
class QuadratureCellAverage(VTKPythonAlgorithmBase):
    """
    Mittelt ELNO/ELGA-Felder (Quadraturpunkt-Daten) je Zelle zu
    gewöhnlichen Zell-Arrays.
    """

    def __init__(self):
        super().__init__(
            nInputPorts=1,
            nOutputPorts=1,
            outputType="vtkDataObject",
        )
        self._mode = 0  # 0: Patterns, 1: einzelnes Feld
        self._patterns = ".*"
        self._field_name = ""
        self._suffix = ""
        self._remove = False

    # ------------------------------------------------------------------
    # GUI-Properties
    # ------------------------------------------------------------------

    @smproperty.intvector(
        name="FieldSelection",
        label="Field Selection",
        default_values=0,
        number_of_elements=1,
    )
    @smdomain.xml("""
        <EnumerationDomain name="enum">
          <Entry value="0" text="Patterns"/>
          <Entry value="1" text="Single Field"/>
        </EnumerationDomain>
        <Documentation>
          Select the fields to average either by regular expressions
          or by picking a single field from a list.
        </Documentation>
    """)
    def SetFieldSelection(self, value):
        if self._mode != int(value):
            self._mode = int(value)
            self.Modified()

    def GetFieldSelection(self):
        return self._mode

    @smproperty.stringvector(
        name="FieldPatterns",
        label="Field Patterns",
        default_values=".*",
        number_of_elements=1,
    )
    @smdomain.xml("""
        <Documentation>
          Comma-separated list of regular expressions.
          All ELNO/ELGA fields whose name matches at least one
          pattern are averaged (case-insensitive).
          Examples:
            SIEF_ELGA, .*ELNO.*, SIGM.*
        </Documentation>
    """)
    @smhint.xml('''<PropertyWidgetDecorator type="GenericDecorator"
        mode="visibility" property="FieldSelection" value="0"/>''')
    def SetFieldPatterns(self, value):
        value = value or ""  # ParaView übergibt None für leere Strings
        if self._patterns != value:
            self._patterns = value
            self.Modified()

    def GetFieldPatterns(self):
        return self._patterns

    @smproperty.stringvector(
        name="FieldName",
        label="Field",
        number_of_elements=1,
    )
    @smdomain.xml("""
        <ArrayListDomain name="array_list" input_domain_name="input_array">
          <RequiredProperties>
            <Property name="Input" function="Input"/>
          </RequiredProperties>
        </ArrayListDomain>
        <Documentation>
          The ELNO/ELGA field to average. The list shows all
          field data arrays of the input.
        </Documentation>
    """)
    @smhint.xml('''<PropertyWidgetDecorator type="GenericDecorator"
        mode="visibility" property="FieldSelection" value="1"/>''')
    def SetFieldName(self, value):
        value = value or ""  # ParaView übergibt None für leere Strings
        if self._field_name != value:
            self._field_name = value
            self.Modified()

    def GetFieldName(self):
        return self._field_name

    @smproperty.stringvector(
        name="Suffix",
        label="Cell Array Suffix",
        default_values="",
        number_of_elements=1,
    )
    @smdomain.xml("""
        <Documentation>
          Appended to the field name. If a cell array with that
          name already exists, "_avg" is appended in addition.
        </Documentation>
    """)
    def SetSuffix(self, value):
        value = value or ""  # ParaView übergibt None für leere Strings
        if self._suffix != value:
            self._suffix = value
            self.Modified()

    def GetSuffix(self):
        return self._suffix

    @smproperty.intvector(
        name="RemoveQuadratureArrays",
        label="Remove Quadrature Arrays",
        default_values=0,
        number_of_elements=1,
    )
    @smdomain.xml("""
        <BooleanDomain name="bool"/>
        <Documentation>
          Remove the averaged source arrays from the field data and
          the ELNO/ELGA offset arrays from the cell data.
        </Documentation>
    """)
    def SetRemoveQuadratureArrays(self, value):
        if self._remove != bool(value):
            self._remove = bool(value)
            self.Modified()

    def GetRemoveQuadratureArrays(self):
        return int(self._remove)

    # ------------------------------------------------------------------
    # VTK Pipeline
    # ------------------------------------------------------------------

    def FillInputPortInformation(self, port, info):
        info.Set(self.INPUT_REQUIRED_DATA_TYPE(), "vtkDataObject")
        return 1

    def RequestDataObject(self, request, inInfo, outInfo):
        inp = self.GetInputData(inInfo, 0, 0)
        if inp is None:
            return 0
        out_info = outInfo.GetInformationObject(0)
        out = out_info.Get(inp.DATA_OBJECT())
        if out is None or out.GetClassName() != inp.GetClassName():
            out = inp.NewInstance()
            out_info.Set(inp.DATA_OBJECT(), out)
        return 1

    def _process(self, ds):
        return average_quadrature_fields(
            ds, self._patterns, self._suffix, self._remove,
            field_name=self._field_name if self._mode == 1 else None,
        )

    def RequestData(self, request, inInfo, outInfo):
        inp = self.GetInputData(inInfo, 0, 0)
        out = self.GetOutputData(outInfo, 0)

        if self._mode == 1:
            print(f"\n{LOG_PREFIX} Feld: {self._field_name}")
            if not self._field_name:
                print(f"{LOG_PREFIX} Kein Feld ausgewählt.")
        else:
            print(f"\n{LOG_PREFIX} Patterns: {self._patterns}")

        if isinstance(inp, vtkCompositeDataSet):
            out.CopyStructure(inp)
            it = inp.NewIterator()
            it.UnRegister(None)
            it.InitTraversal()
            nleaves = 0
            ncreated = 0
            while not it.IsDoneWithTraversal():
                leaf = it.GetCurrentDataObject()
                if isinstance(leaf, vtkDataSet):
                    copy = leaf.NewInstance()
                    copy.ShallowCopy(leaf)
                    ncreated += len(self._process(copy))
                    out.SetDataSet(it, copy)
                    nleaves += 1
                elif leaf is not None:
                    out.SetDataSet(it, leaf)
                it.GoToNextItem()
            print(f"{LOG_PREFIX} {nleaves} Blöcke, {ncreated} Zell-Arrays erzeugt")
        elif isinstance(inp, vtkDataSet):
            out.ShallowCopy(inp)
            created = self._process(out)
            print(f"{LOG_PREFIX} {len(created)} Zell-Arrays erzeugt")
        else:
            out.ShallowCopy(inp)
            print(f"{LOG_PREFIX} Eingabetyp {inp.GetClassName()} nicht unterstützt "
                  f"– Daten werden durchgereicht.")

        return 1
