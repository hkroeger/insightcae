/*
 * This file is part of Insight CAE, a workbench for Computer-Aided Engineering
 * Copyright (C) 2026  Hannes Kroeger <hannes@kroegeronline.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#include "base/exception.h"
#include "base/exceptionhandling.h"
#include "base/linearalgebra.h"
#include "base/boost_include.h"

#include "batchscreenshot.h"
#include "cadfeature.h"
#include "cadmodel.h"
#include "parser.h"

#include "vtkSmartPointer.h"
#include "vtkImageData.h"
#include "vtkImageReader2.h"
#include "vtkPNGReader.h"
#include "vtkJPEGReader.h"
#include "vtkBMPReader.h"
#include "vtkTIFFReader.h"
#include "vtkPNMReader.h"

#include <cmath>
#include <iostream>

using namespace insight;
using namespace insight::cad;


void check(bool cond, const std::string& what)
{
    if (!cond)
        throw insight::Exception("check failed: "+what);
    std::cout<<"ok: "<<what<<std::endl;
}

bool isClose(const arma::mat& a, const arma::mat& b, double tol=1e-10)
{
    return arma::norm(a-b, 2)<tol;
}

template<class F>
void checkThrows(F f, const std::string& what)
{
    bool thrown=false;
    try { f(); }
    catch (const insight::Exception& e)
    {
        thrown=true;
        std::cout<<"  (message: "<<e.message()<<")"<<std::endl;
    }
    check(thrown, what);
}


struct ImageInfo
{
    int w=0, h=0;
    std::size_t nonWhite=0;
};

ImageInfo readImage(vtkSmartPointer<vtkImageReader2> r, const boost::filesystem::path& f)
{
    r->SetFileName(f.string().c_str());
    r->Update();
    auto* img=r->GetOutput();
    int dims[3];
    img->GetDimensions(dims);
    ImageInfo ii;
    ii.w=dims[0]; ii.h=dims[1];
    int nc=img->GetNumberOfScalarComponents();
    for (int y=0; y<dims[1]; ++y)
        for (int x=0; x<dims[0]; ++x)
        {
            bool white=true;
            for (int c=0; c<std::min(nc,3); ++c)
                white = white && img->GetScalarComponentAsDouble(x, y, 0, c) > 245.;
            if (!white) ++ii.nonWhite;
        }
    return ii;
}


int main(int, char*[])
{
    try
    {
        // ===== specification parsing
        {
            auto r=parseScreenshotSpec("model.png");
            check(r.file=="model.png", "file name");
            check(r.viewName=="iso", "default view is iso");
            check(isClose(r.viewDir, vec3(-1,1,-1)/std::sqrt(3.)), "iso view direction");
            check(std::fabs(arma::dot(r.viewDir, r.upDir))<1e-12, "iso: up orthogonal to view");
            check(!r.focus && !r.parallelScale, "no focus and scale by default");

            r=parseScreenshotSpec("top.jpg,view=top");
            check(isClose(r.viewDir, vec3(0,0,-1)) && isClose(r.upDir, vec3(0,1,0)), "top preset");

            r=parseScreenshotSpec("a.png, dir=2:0:0 ,focus=1:2:3,scale=0.5");
            check(r.viewName=="custom", "custom view name");
            check(isClose(r.viewDir, vec3(1,0,0)), "dir is normalized");
            check(isClose(r.upDir, vec3(0,0,1)), "default up is EZ");
            check(r.focus && isClose(*r.focus, vec3(1,2,3)), "focus");
            check(r.parallelScale && std::fabs(*r.parallelScale-0.5)<1e-15, "scale");

            r=parseScreenshotSpec("a.png,dir=0:0:-1");
            check(isClose(r.upDir, vec3(0,1,0)), "default up falls back to EY when dir is along EZ");

            r=parseScreenshotSpec("a.png,dir=1:0:0,up=1:0:1");
            check(isClose(r.upDir, vec3(0,0,1)), "up is orthogonalized");

            r=parseScreenshotSpec("a.png,view=front,up=1:0:0");
            check(isClose(r.viewDir, vec3(0,1,0)) && isClose(r.upDir, vec3(1,0,0)), "up overrides preset");

            checkThrows([]{ parseScreenshotSpec(",view=top"); }, "missing file name");
            checkThrows([]{ parseScreenshotSpec("a.png,view=diagonal"); }, "unknown view");
            checkThrows([]{ parseScreenshotSpec("a.png,zoom=2"); }, "unknown key");
            checkThrows([]{ parseScreenshotSpec("a.png,top"); }, "no key=value");
            checkThrows([]{ parseScreenshotSpec("a.png,dir=1:0"); }, "vector with two components");
            checkThrows([]{ parseScreenshotSpec("a.png,dir=1:x:0"); }, "malformed number");
            checkThrows([]{ parseScreenshotSpec("a.png,dir=0:0:0"); }, "zero direction");
            checkThrows([]{ parseScreenshotSpec("a.png,dir=1:0:0,up=2:0:0"); }, "up parallel to dir");
            checkThrows([]{ parseScreenshotSpec("a.png,scale=-1"); }, "negative scale");

            auto s=parseImageSize("640x480");
            check(s.first==640 && s.second==480, "image size");
            checkThrows([]{ parseImageSize("640"); }, "image size without height");
            checkThrows([]{ parseImageSize("0x480"); }, "zero image size");
        }

        // ===== feature selection
        auto m = std::make_shared<cad::Model>();
        {
            std::string scr=
                "b: Box(O, EX, EY, EZ);\n"
                "c=Cylinder(10*EX, 12*EX, 1);\n";
            int failloc=-1;
            if (!parseISCADModel(scr, m.get(), &failloc))
                throw insight::Exception("Parser failed at \"%s\"", scr.substr(failloc).c_str());

            auto n=screenshotFeatureNames(*m);
            check(n==std::vector<std::string>{"b"}, "default: components only");
            n=screenshotFeatureNames(*m, {"c"});
            check(n==std::vector<std::string>{"c"}, "explicit selection");
            checkThrows([&]{ screenshotFeatureNames(*m, {"nonexistent"}); }, "unknown feature");

            auto m2 = std::make_shared<cad::Model>();
            std::string scr2="x=Box(O, EX, EY, EZ);\ny=Box(2*EX, EX, EY, EZ);\n";
            if (!parseISCADModel(scr2, m2.get(), &failloc))
                throw insight::Exception("Parser failed");
            n=screenshotFeatureNames(*m2);
            check(n.size()==2, "no components: all modelsteps");
        }

        // ===== rendering
        {
            auto d=boost::filesystem::temp_directory_path()
                     / boost::filesystem::unique_path("cad_batchscreenshot-%%%%%%");
            boost::filesystem::create_directories(d);
            std::cout<<"writing images to "<<d.string()<<std::endl;

            renderModelScreenshots(
                *m,
                {
                    parseScreenshotSpec((d/"iso.png").string()),
                    parseScreenshotSpec((d/"top.jpg").string()+",view=top"),
                    parseScreenshotSpec((d/"front.bmp").string()+",view=front"),
                    parseScreenshotSpec((d/"right.tif").string()+",view=right"),
                    parseScreenshotSpec((d/"custom.ppm").string()+",dir=1:1:0,up=0:0:1,focus=0.5:0.5:0.5,scale=2"),
                    parseScreenshotSpec((d/"away.png").string()+",view=top,focus=100:100:0,scale=1")
                },
                160, 120, {}, &std::cout );

            auto chk=[&](vtkSmartPointer<vtkImageReader2> r, const std::string& fn, double minFraction)
            {
                check(boost::filesystem::exists(d/fn), fn+" written");
                auto ii=readImage(r, d/fn);
                check(ii.w==160 && ii.h==120, fn+": image size 160x120");
                std::cout<<"  "<<fn<<": "<<ii.nonWhite<<" non-white pixels"<<std::endl;
                if (minFraction>0)
                    check(ii.nonWhite > minFraction*160*120, fn+": shows geometry");
                return ii;
            };
            chk(vtkSmartPointer<vtkPNGReader>::New(), "iso.png", 0.2);
            chk(vtkSmartPointer<vtkJPEGReader>::New(), "top.jpg", 0.2);
            chk(vtkSmartPointer<vtkBMPReader>::New(), "front.bmp", 0.2);
            chk(vtkSmartPointer<vtkTIFFReader>::New(), "right.tif", 0.2);
            // unit box along (1,1,0), half image height 2: 1.41 x 1 of 5.33 x 4 -> ~6.6 % of the image
            auto custom=chk(vtkSmartPointer<vtkPNMReader>::New(), "custom.ppm", 0.03);
            auto away=chk(vtkSmartPointer<vtkPNGReader>::New(), "away.png", 0);
            check(away.nonWhite < custom.nonWhite/10, "focus far from the model: geometry not in view");

            checkThrows([&]{
                renderModelScreenshots(*m, {parseScreenshotSpec((d/"x.gif").string())}, 10, 10);
            }, "unsupported image format");

            boost::filesystem::remove_all(d); // kept for inspection, if a check failed
        }

        std::cout<<"all checks passed"<<std::endl;
    }
    catch (...)
    {
        insight::printCurrentException();
        return -1;
    }
    return 0;
}
