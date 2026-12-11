project(toolkit_gui)


find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets Charts Network Multimedia MultimediaWidgets OpenGLWidgets)
find_package(OCC REQUIRED)



add_library(toolkit_gui SHARED
    qtextensions.h qtextensions.cpp
    qtboosttypetraits.h
    translations.cpp

    iqgroupingitemmodel.h iqgroupingitemmodel.cpp

    iqvtkviewer.h iqvtkviewer.cpp

    iscadmetatyperegistrator.cpp
    iscadmetatyperegistrator.h

    dialogs/defineplanedialog.h dialogs/defineplanedialog.cpp


    cadmodel3dviewer.h cadmodel3dviewer.cpp

    iqiscadmodelgenerator.h iqiscadmodelgenerator.cpp
    iqiscadmodelrebuilder.h iqiscadmodelrebuilder.cpp
    iqiscadscriptmodelgenerator.h iqiscadscriptmodelgenerator.cpp
    iqiscadscriptjob.h iqiscadscriptjob.cpp
    iqiscadscriptjobscheduler.h iqiscadscriptjobscheduler.cpp

    iqcaditemmodel.h
    iqcaditemmodel.cpp
    iqcaditemmodel_contextmenu.cpp
    iqcaditemmodel_featurecreation.cpp

    iqpickinteractorstyle.h iqpickinteractorstyle.cpp

    qoccviewwidget.h qoccviewwidget.cpp
    iqcadmodel3dviewer.h iqcadmodel3dviewer.cpp
    iqvtkcadmodel3dviewer.h iqvtkcadmodel3dviewer.cpp

    editorwithsavablestate.h editorwithsavablestate.cpp

    iqundoredostack.h iqundoredostack.cpp
    iqcadmodel3dviewer/iqvtkviewerstate.h iqcadmodel3dviewer/iqvtkviewerstate.cpp
    iqcadmodel3dviewer/iqvtkcadmodel3dviewerrotation.h iqcadmodel3dviewer/iqvtkcadmodel3dviewerrotation.cpp
    iqcadmodel3dviewer/iqvtkcadmodel3dviewerpanning.h iqcadmodel3dviewer/iqvtkcadmodel3dviewerpanning.cpp
    iqcadmodel3dviewer/iqvtkcadmodel3dviewer_highlightitem.cpp
    iqcadmodel3dviewer/iqvtkcadmodel3dviewer_subshapeselection.cpp
    iqcadmodel3dviewer/iqvtkcadmodel3dviewer_clippingplanes.cpp
    iqcadmodel3dviewer/iqvtkbackgroundimage.h iqcadmodel3dviewer/iqvtkbackgroundimage.cpp

    iqcadmodel3dviewer/viewwidgetaction.h iqcadmodel3dviewer/viewwidgetaction.cpp
    iqcadmodel3dviewer/viewwidgetinsertids.h iqcadmodel3dviewer/viewwidgetinsertids.cpp
    iqcadmodel3dviewer/qwidgettoinputreceiveradapter.h
    iqcadmodel3dviewer/touchpadnavigationmanager.h iqcadmodel3dviewer/touchpadnavigationmanager.cpp
    iqcadmodel3dviewer/inventornavigationmanager.h iqcadmodel3dviewer/inventornavigationmanager.cpp
    iqcadmodel3dviewer/navigationmanager.h iqcadmodel3dviewer/navigationmanager.cpp
    iqcadmodel3dviewer/selectionlogic.h
    iqcadmodel3dviewer/viewwidgetactionhost.h
    iqcadmodel3dviewer/inputreceiver.h
    iqcadmodel3dviewer/viewstate.h iqcadmodel3dviewer/viewstate.cpp
    iqcadmodel3dviewer/iqvtkvieweractions/iqvtkcadmodel3dviewermeasurepoints.h iqcadmodel3dviewer/iqvtkvieweractions/iqvtkcadmodel3dviewermeasurepoints.cpp
    iqcadmodel3dviewer/iqvtkvieweractions/iqvtkcadmodel3dviewermeasurediameter.h iqcadmodel3dviewer/iqvtkvieweractions/iqvtkcadmodel3dviewermeasurediameter.cpp
    iqcadmodel3dviewer/iqvtkvieweractions/iqvtkcadmodel3dviewerpickpoint.h iqcadmodel3dviewer/iqvtkvieweractions/iqvtkcadmodel3dviewerpickpoint.cpp
    iqcadmodel3dviewer/iqvtkvieweractions/iqvtkviewwidgetinsertids.h iqcadmodel3dviewer/iqvtkvieweractions/iqvtkviewwidgetinsertids.cpp
    iqcadmodel3dviewer/iqvtkvieweractions/iqvtkselectcadentity.h iqcadmodel3dviewer/iqvtkvieweractions/iqvtkselectcadentity.cpp
    iqcadmodel3dviewer/iqvtkvieweractions/orientbackgroundimage.h iqcadmodel3dviewer/iqvtkvieweractions/orientbackgroundimage.cpp
    iqcadmodel3dviewer/iqvtkvieweractions/iqvtkmanipulatecoordinatesystem.h iqcadmodel3dviewer/iqvtkvieweractions/iqvtkmanipulatecoordinatesystem.cpp
    iqcadmodel3dviewer/iqvtkvieweractions/orientbackgroundimagecoordinatesdialog.h iqcadmodel3dviewer/iqvtkvieweractions/orientbackgroundimagecoordinatesdialog.cpp
    iqcadmodel3dviewer/iqvtkcadmodel3dviewersettingsdialog.h iqcadmodel3dviewer/iqvtkcadmodel3dviewersettingsdialog.cpp

    iqvtkconstrainedsketcheditor.h iqvtkconstrainedsketcheditor.cpp
    iqvtkconstrainedsketcheditor/iqvtkdragpoint.h iqvtkconstrainedsketcheditor/iqvtkdragpoint.cpp
    iqvtkconstrainedsketcheditor/iqvtkdragdimensionlineaction.h iqvtkconstrainedsketcheditor/iqvtkdragdimensionlineaction.cpp
    iqvtkconstrainedsketcheditor/iqvtkdragangledimensionaction.h iqvtkconstrainedsketcheditor/iqvtkdragangledimensionaction.cpp
    iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerplanepointbasedaction.h iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerplanepointbasedaction.cpp
    iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerdrawpoint.h iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerdrawpoint.cpp
    iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerdrawline.h iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerdrawline.cpp
    iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerdrawrectangle.h iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerdrawrectangle.cpp
    iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerdrawarc.h iqvtkconstrainedsketcheditor/iqvtkcadmodel3dviewerdrawarc.cpp
    iqvtkconstrainedsketcheditor/iqconstrainedsketchlayerlistmodel.h iqvtkconstrainedsketcheditor/iqconstrainedsketchlayerlistmodel.cpp
    iqvtkconstrainedsketcheditor/iqconstrainedsketchentitylistmodel.h iqvtkconstrainedsketcheditor/iqconstrainedsketchentitylistmodel.cpp
    iqvtkconstrainedsketcheditor/iqvtkselectconstrainedsketchentity.h iqvtkconstrainedsketcheditor/iqvtkselectconstrainedsketchentity.cpp
    iqvtkconstrainedsketcheditor/iqvtksplitline.h iqvtkconstrainedsketcheditor/iqvtksplitline.cpp

    iqcadtransformationcommand.h iqcadtransformationcommand.cpp
    iqvectordirectioncommand.h iqvectordirectioncommand.cpp
    iqvtkiscadmodeldisplay.h iqvtkiscadmodeldisplay.cpp
    iqvtkkeepfixedsizecallback.h iqvtkkeepfixedsizecallback.cpp

    pointertransient.cpp
    pointertransient.h
   # qoccviewercontext.cpp
   # qoccviewercontext.h
    occtwindow.cpp
    occtwindow.h
    occguitools.h occguitools.cpp


    qvariableitem.cpp
    qvariableitem.h
    qmodelstepitem.cpp
    qmodelstepitem.h
    qdatumitem.cpp
    qdatumitem.h
    qevaluationitem.cpp
    qevaluationitem.h

    qmodeltree.cpp
    qmodeltree.h


    postprocactionvisualizer.h postprocactionvisualizer.cpp
    postprocactionvisualizers/hydrostaticsvisualizer.cpp
    postprocactionvisualizers/distancevisualizer.cpp
    postprocactionvisualizers/anglevisualizer.cpp
    postprocactionvisualizers/solidpropertiesvisualizer.cpp

       parametereditorwidget.cpp
       iqoccparametersetdisplay.h iqoccparametersetdisplay.cpp
       iqvtkparametersetdisplay.h iqvtkparametersetdisplay.cpp

       iqremoteexecutionstate.h iqremoteexecutionstate.cpp


       iqhierarchicaldatamodel.h iqhierarchicaldatamodel.cpp
       iqhierarchicaldataelement.h iqhierarchicaldataelement.cpp
       iqparametersetmodel.h iqparametersetmodel.cpp
       iqofdictmodel.h iqofdictmodel.cpp
       iqofdicteditor.h iqofdicteditor.cpp
       iqfunctionobjectlistmodel.h iqfunctionobjectlistmodel.cpp
       iqfunctionobjecteditor.h iqfunctionobjecteditor.cpp
       iqfilteredparametersetmodel.h iqfilteredparametersetmodel.cpp
       iqparametersetmodelobserver.h iqparametersetmodelobserver.cpp
       iqparameterbinding.h iqparameterbinding.cpp
       iqembeddedparametereditor.h iqembeddedparametereditor.cpp
       iqarrayelementselector.h iqarrayelementselector.cpp
       iqparameterchildrenform.h iqparameterchildrenform.cpp
       iqparametersetwizard.h iqparametersetwizard.cpp
       iqcollapsiblesection.h iqcollapsiblesection.cpp

       iqresultsetfiltermodel.h iqresultsetfiltermodel.cpp
       iqparameter.cpp iqparameter.h
       iqparameters/iqsubsetparameter.h iqparameters/iqsubsetparameter.cpp
       iqparameters/iqintparameter.cpp iqparameters/iqintparameter.h
       iqparameters/iqdoubleparameter.cpp iqparameters/iqdoubleparameter.h
       iqparameters/iqsimpledimensionedparameter.cpp iqparameters/iqsimpledimensionedparameter.h
       iqparameters/iqvectorparameter.cpp iqparameters/iqvectorparameter.h
       iqparameters/iqstringparameter.cpp iqparameters/iqstringparameter.h
       iqparameters/iqboolparameter.cpp iqparameters/iqboolparameter.h
       iqparameters/iqpathparameter.cpp iqparameters/iqpathparameter.h
       iqparameters/iqmatrixparameter.cpp iqparameters/iqmatrixparameter.h
       iqparameters/iqdirectoryparameter.cpp iqparameters/iqdirectoryparameter.h
       iqparameters/iqopenfoamcasedirectoryparameter.cpp iqparameters/iqopenfoamcasedirectoryparameter.h
       iqparameters/iqselectionparameter.cpp iqparameters/iqselectionparameter.h
       iqparameters/iqarrayparameter.cpp iqparameters/iqarrayparameter.h
       iqparameters/iqselectablesubsetparameter.cpp iqparameters/iqselectablesubsetparameter.h
       iqparameters/iqdoublerangeparameter.cpp iqparameters/iqdoublerangeparameter.h
       iqparameters/iqarrayelementparameter.cpp iqparameters/iqarrayelementparameter.h
       iqparameters/iqpropertylibraryselectionparameter.cpp iqparameters/iqpropertylibraryselectionparameter.h
       iqparameters/iqspatialtransformationparameter.cpp iqparameters/iqspatialtransformationparameter.h
       iqparameters/iqlabeledarrayparameter.h iqparameters/iqlabeledarrayparameter.cpp
       iqparameters/iqlabeledarraykeyselectionparameter.h iqparameters/iqlabeledarraykeyselectionparameter.cpp
       iqparameters/iqlabeledarrayelementparameter.h iqparameters/iqlabeledarrayelementparameter.cpp
       iqparameters/iqdateparameter.h iqparameters/iqdateparameter.cpp
       iqparameters/iqdatetimeparameter.h iqparameters/iqdatetimeparameter.cpp
       iqparameters/iqcadgeometryparameter.h iqparameters/iqcadgeometryparameter.cpp
       iqparameters/iqcadsketchparameter.h iqparameters/iqcadsketchparameter.cpp

       iqsupplementedinputdatamodel.h iqsupplementedinputdatamodel.cpp
       iqtrafficlight.h iqtrafficlight.cpp

       iqremoteservereditdialog.h
       iqremoteservereditdialog.cpp

       iqselectremotehosttypedialog.h
       iqselectremotehosttypedialog.cpp

       iqremoteserverlistmodel.h
       iqremoteserverlistmodel.cpp

       iqaddfilterdialog.cpp iqaddfilterdialog.h
       iqselectresultelementsdialog.h iqselectresultelementsdialog.cpp
       iqresultsetdisplayerwidget.h iqresultsetdisplayerwidget.cpp
       iqresultsetcomparisonmodel.h iqresultsetcomparisonmodel.cpp
       iqresultsetcomparisonwidget.h iqresultsetcomparisonwidget.cpp
       iqchartcomparisondisplay.h iqchartcomparisondisplay.cpp

       iqdebugstream.cpp iqdebugstream.h
       qinsighterror.cpp qinsighterror.h
       email.cpp email.h
       mimetypemanager.cpp mimetypemanager.h

       of_clean_case.cpp of_clean_case.h
       snappyhexmesh_gui.cpp snappyhexmesh_gui.h
       cadparametersetvisualizer.cpp cadparametersetvisualizer.h
       iqdebouncedjobscheduler.cpp iqdebouncedjobscheduler.h
       iqparametersetvisualizationscheduler.cpp iqparametersetvisualizationscheduler.h
       logviewerwidget.cpp logviewerwidget.h
       iqgraphprogressdisplayer.cpp iqgraphprogressdisplayer.h
       iqsimulationtimedisplay.cpp iqsimulationtimedisplay.h
       progressrelay.cpp progressrelay.h
       insightcaeapplication.cpp insightcaeapplication.h
       iqremotefoldermodel.h iqremotefoldermodel.cpp
       remotedirselector.cpp remotedirselector.h
       qexecutionworkspacedialog.cpp qexecutionworkspacedialog.h
       iqserverlaunchdialog.cpp iqserverlaunchdialog.h
       iqremoteserverstatus.cpp iqremoteserverstatus.h
       remotesync.cpp remotesync.h
       sdmdiarea.cpp sdmdiarea.h
       blockmeshvisualization.h blockmeshvisualization.cpp
       blockmeshtemplatevisualizer.h blockmeshtemplatevisualizer.cpp
       metatypes.cpp metatypes.h
       iqparaviewdialog.h iqparaviewdialog.cpp
       iqremoteparaviewdialog.cpp iqremoteparaviewdialog.h
       iqfiledownloader.h iqfiledownloader.cpp
       iqwaitanimation.h iqwaitanimation.cpp
       analysisguilibrary.h analysisguilibrary.cpp
       wslinstallation.h wslinstallation.cpp
       iqexternalprogramsmodel.h iqexternalprogramsmodel.cpp

       iqcadexceptiondisplaydialog.h iqcadexceptiondisplaydialog.cpp

       iqconfigureexternalprogramsdialog.h iqconfigureexternalprogramsdialog.cpp
       iqglobalconfigurationmodel.h
       iqmanagereporttemplatesdialog.h iqmanagereporttemplatesdialog.cpp

       iqsetupwsldistributionwizard.h iqsetupwsldistributionwizard.cpp

       qanalysisthread.cpp qanalysisthread.h
       qactionprogressdisplayerwidget.cpp qactionprogressdisplayerwidget.h

       iqresultsetmodel.cpp iqresultsetmodel.h
       iqhierarchicaldatafilterproxymodel.h iqhierarchicaldatafilterproxymodel.cpp
       iqfilteredresultsetmodel.h iqfilteredresultsetmodel.cpp
       qresultelements/qcomment.cpp qresultelements/qcomment.h
       qresultelements/qimage.cpp qresultelements/qimage.h
       qresultelements/iqvideo.cpp qresultelements/iqvideo.h
       qresultelements/qchart.cpp qresultelements/qchart.h
       qresultelements/qattributeresulttable.cpp qresultelements/qattributeresulttable.h
       qresultelements/qscalarresult.cpp qresultelements/qscalarresult.h
       qresultelements/qtabularresult.cpp qresultelements/qtabularresult.h
       qresultelements/qvectorresult.cpp qresultelements/qvectorresult.h
       qresultelements/qresultsection.cpp qresultelements/qresultsection.h

       parametersetwithguicontext.h parametersetwithguicontext.cpp


       iqcadexceptiondisplaydialog.ui
       iqconfigureexternalprogramsdialog.ui
       iqmanagereporttemplatesdialog.ui
       iqsetupwsldistributionwizard.ui
       iqremoteparaviewdialog.ui
       iqparaviewdialog.ui
       remotedirselector.ui
       qexecutionworkspacedialog.ui
       of_clean_case.ui
       iqaddfilterdialog.ui
       iqselectresultelementsdialog.ui
       iqresultsetdisplayerwidget.ui
       iqselectremotehosttypedialog.ui
       iqremoteservereditdialog.ui
       iqcadmodel3dviewer/iqvtkvieweractions/orientbackgroundimagecoordinatesdialog.ui
       dialogs/defineplanedialog.ui
       iqcadmodel3dviewer/iqvtkcadmodel3dviewersettingsdialog.ui


       toolkit_gui.qrc insightcae_gui.qrc
       iqgraphprogresschart.h iqgraphprogresschart.cpp
       iqchartinteractivelegend.h iqchartinteractivelegend.cpp
       iqlineseriesdata.h iqlineseriesdata.cpp
       iqinplaceeditorwidget.h iqinplaceeditorwidget.cpp
       iqzoomableimageview.h iqzoomableimageview.cpp
       iqbackgroundtask.h iqbackgroundtask.cpp
       iqparametersetmodel_dragdrop.cpp
)
target_add_PDL(toolkit_gui)
target_enable_qt(toolkit_gui)

# --export-all-symbols is not sufficient for signal/slots to work across DLLs
include(GenerateExportHeader)
generate_export_header(toolkit_gui)
target_compile_definitions(toolkit_gui PRIVATE toolkit_gui_EXPORTS)

target_link_libraries(toolkit_gui
 toolkit toolkit_cad insightcad toolkit_remote
 Qt6::Widgets Qt6::Charts Qt6::Network Qt6::Multimedia Qt6::MultimediaWidgets Qt6::OpenGLWidgets
 ${OCC_GUI_LIBRARIES}
 ${DXFLIB_LIBRARIES}
)

target_include_directories(toolkit_gui
  PUBLIC ${QT_INCLUDES}
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}> $<INSTALL_INTERFACE:include/insightcae>
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
 )

target_setup_gettext(toolkit_gui toolkit_gui)

if (INSIGHT_DEVELOPMENT_FILES)
 install(
    TARGETS toolkit_gui EXPORT toolkit_gui_targets
    LIBRARY DESTINATION lib
    COMPONENT ${INSIGHT_INSTALL_COMPONENT}
    )
 export(EXPORT toolkit_gui_targets
  FILE "${INSIGHT_CMAKE_CONFIG_DIR_BIN}/InsightCAEToolkitGUITarget.cmake"
  NAMESPACE insight::
 )
 install(EXPORT toolkit_gui_targets
  FILE InsightCAEToolkitGUITarget.cmake
  NAMESPACE insight::
  DESTINATION ${INSIGHT_ConfigPackageLocation}
 )
else()
 install(
    TARGETS toolkit_gui
    LIBRARY DESTINATION lib
    COMPONENT ${INSIGHT_INSTALL_COMPONENT}
    )
endif()

install(TARGETS toolkit_gui LIBRARY DESTINATION lib)
