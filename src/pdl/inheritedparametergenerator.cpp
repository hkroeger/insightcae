#include "inheritedparametergenerator.h"


defineType(InheritedParameterGenerator);


InheritedParameterGenerator::InheritedParameterGenerator(
    Mode mode,
    const std::string& path,
    const boost::optional<ParameterGeneratorPtr>& value )
    : ParameterGenerator(""),
    mode_(mode),
    value_(value)
{
    setName(path);
    if (value_)
    {
        auto p = path.rfind('/');
        (*value_)->setName( p==std::string::npos ? path : path.substr(p+1) );
    }
}




ParameterSetEntry InheritedParameterGenerator::createDelete(
    const std::string& path,
    const boost::optional<ParameterGeneratorPtr>& value )
{
    return std::make_shared<InheritedParameterGenerator>(
        Mode::Delete, path, value );
}




ParameterSetEntry InheritedParameterGenerator::createDefault(
    const std::string& path,
    const ParameterGeneratorPtr& value )
{
    return std::make_shared<InheritedParameterGenerator>(
        Mode::Default, path, value );
}




ParameterSetEntry InheritedParameterGenerator::createDefaultFromText(
    const std::string& path,
    const std::string& textValue )
{
    auto g = std::make_shared<InheritedParameterGenerator>(
        Mode::Default, path, boost::none );
    g->textValue_ = textValue;
    return g;
}




std::string InheritedParameterGenerator::statement() const
{
    return mode_==Mode::Delete ? "delete" : "default";
}




void InheritedParameterGenerator::setPath(const std::string& containerPath)
{
    ParameterGenerator::setPath(containerPath);
    if (value_)
    {
        auto p = name.rfind('/');
        (*value_)->setPath(
            joinPath( containerPath,
                      p==std::string::npos ? std::string() : name.substr(0, p) ) );
    }
}




void InheritedParameterGenerator::cppAddRequiredInclude(
    std::set<std::string>& headers ) const
{
    if (value_)
    {
        (*value_)->cppAddRequiredInclude(headers);
    }
}




std::string InheritedParameterGenerator::cppInsightType() const
{
    throw PDLException("internal error: modification of inherited parameter "+name+" has no type");
}




std::string InheritedParameterGenerator::cppStaticType() const
{
    throw PDLException("internal error: modification of inherited parameter "+name+" has no type");
}




std::string InheritedParameterGenerator::cppDefaultValueExpression() const
{
    throw PDLException("internal error: modification of inherited parameter "+name+" has no value expression");
}




void InheritedParameterGenerator::cppWriteModificationStatement(
    std::ostream& os,
    const std::string& psvarname ) const
{
    os << "{ // " << name << " = " << statement() << "\n"
       << "auto& dp = " << psvarname << ".get<insight::Parameter>(\"" << name << "\");\n";

    if (value_)
    {
        (*value_)->cppWriteCreateStatement(os, "dv");
        os << "\ndp.assignValueFrom(*dv);\n";
    }
    else if (textValue_)
    {
        std::string esc;
        for (char c: *textValue_)
        {
            if (c=='\\' || c=='"') esc+='\\';
            if (c=='\n') { esc+="\\n"; continue; }
            esc+=c;
        }
        os << "dp.setValueFromString(\"" << esc << "\");\n";
    }

    if (mode_==Mode::Delete)
    {
        os << "dp.setHidden(true);\n";
    }

    os << "}\n";
}
