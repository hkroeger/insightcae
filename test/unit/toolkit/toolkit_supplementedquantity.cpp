#include "base/supplementedinputdata.h"
#include "base/exception.h"
#include "base/progressdisplayer.h"
#include "base/warningdispatcher.h"

#include <iostream>
#include <atomic>
#include <mutex>
#include <set>
#include <cstdlib>

using namespace std;
using namespace insight;


/**
 * diamond dependency:
 *   a; b(a); c(a); d(b,c); e independent
 */
struct DiamondSID
    : public supplementedInputDataBase
{
    Supplemented<double> a_, b_, c_, d_, e_;

    std::atomic<int> concurrent{0}, maxConcurrent{0};

    void enterSection()
    {
        int n=++concurrent;
        int m=maxConcurrent;
        while (n>m && !maxConcurrent.compare_exchange_weak(m, n)) {}
        boost::this_thread::sleep_for(boost::chrono::milliseconds(200));
        --concurrent;
    }

    DiamondSID(bool failB)
        : supplementedInputDataBase(boost::filesystem::path("."))
    {
        a_ = deferred("a", [this]() { return 1.; });
        b_ = deferred("b", [this,failB]()
                      {
                          enterSection();
                          if (failB) throw insight::Exception("b is broken");
                          return a_+1.;
                      });
        c_ = deferred("c", [this](ActionProgress& ap)
                      {
                          ap.message("computing c");
                          enterSection();
                          return a_+2.;
                      });
        d_ = deferred("d", [this]() { return b_+c_; });
        e_ = deferred("e", [this]() { return 10.; });

        reportSupplementQuantity("b", b_, "value of b");
        reportSupplementQuantity("c", c_, "value of c");
        reportSupplementQuantity("plain", 3., "value of plain");
    }
};


/**
 * chain of dependencies, longer than the number of worker threads
 * (checks for absence of deadlocks)
 */
struct ChainSID
    : public supplementedInputDataBase
{
    std::vector<Supplemented<int> > q_;

    ChainSID(int n)
        : supplementedInputDataBase(boost::filesystem::path("."))
    {
        q_.resize(n);
        // register in reverse order: workers start with the most dependent quantity
        for (int i=n-1; i>=0; --i)
        {
            q_[i] = deferred(
                "q"+std::to_string(i),
                [this,i]() -> int { return i==0 ? 0 : q_[i-1].get()+1; } );
        }
    }
};


struct CyclicSID
    : public supplementedInputDataBase
{
    Supplemented<int> x_;

    CyclicSID()
        : supplementedInputDataBase(boost::filesystem::path("."))
    {
        x_ = deferred("x", [this]() -> int { return x_.get()+1; } );
    }
};


/**
 * issues warnings in deferred computations, one of which fails
 */
struct WarningSID
    : public supplementedInputDataBase
{
    Supplemented<double> warns_, fails_, fine_;

    WarningSID()
        : supplementedInputDataBase(boost::filesystem::path("."))
    {
        warns_ = deferred("warns", []()
        {
            insight::Warning("value is questionable");
            return 1.;
        });
        fails_ = deferred("fails", []() -> double
        {
            insight::Warning("about to fail");
            throw insight::Exception("broken input");
        });
        fine_ = deferred("fine", []() { return 2.; });
    }
};


/**
 * records, which progress displays were created and finished
 */
struct RecordingDisplayer
    : public ProgressDisplayer
{
    std::mutex m;
    std::vector<std::string> created; // in order of creation
    std::set<std::string> finished;
    std::map<std::string, double> lastValue;

    void setActionProgressValue(const std::string& path, double value) override
    {
        std::lock_guard<std::mutex> l(m);
        if (!lastValue.count(path)) created.push_back(path);
        lastValue[path]=value;
    }
    void setMessageText(const std::string&, const std::string&) override {}
    void finishActionProgress(const std::string& path) override
    {
        std::lock_guard<std::mutex> l(m);
        finished.insert(path);
    }
    void reset() override {}
    void update(const ProgressState&) override {}
    void logMessage(const std::string&) override {}

    bool wasCreated(const std::string& path)
    {
        std::lock_guard<std::mutex> l(m);
        return std::find(created.begin(), created.end(), path)!=created.end();
    }

    bool allFinished()
    {
        std::lock_guard<std::mutex> l(m);
        for (const auto& c: created)
            if (!finished.count(c)) return false;
        return true;
    }
};


/**
 * named constraints: require (with blame), a ConstraintViolation in a
 * deferred quantity, waived constraint of a "base class"
 */
struct ConstraintSID
    : public supplementedInputDataBase
{
    Supplemented<double> geom_, dep_, free_;

    ConstraintSID(bool violateA, bool violateDeferred, bool waiveB)
        : supplementedInputDataBase(boost::filesystem::path("."))
    {
        require(!violateA, "test.a", "a is violated", {"x/y", "z"});
        require(false, "test.b", "b is always violated (waived in the derived class)");
        require(true, "test.c", "never violated");
        geom_ = deferred("geometry", [violateDeferred]()
        {
            if (violateDeferred)
                throw ConstraintViolation("test.geom", "geometry too small", {"geometry/L"});
            return 1.;
        });
        dep_ = deferred("dependent", [this]() { return geom_+1.; });
        free_ = deferred("independent", []() { return 2.; });
        if (waiveB) waive("test.b");
    }
};


template<class F>
std::string expectThrow(F f)
{
    try
    {
        f();
    }
    catch (const std::exception& e)
    {
        return e.what();
    }
    throw insight::Exception("expected an exception");
}


int main()
{
    try
    {
        {
            cout<<"== successful, parallel"<<endl;
            DiamondSID sid(false);
            sid.computeAll();
            insight::assertion(sid.complete(), "expected complete");
            insight::assertion(sid.errors().empty(), "expected no errors");
            insight::assertion(fabs(sid.d_-5.)<1e-10, "unexpected value of d: %g", double(sid.d_));
            if (boost::thread::hardware_concurrency()>1)
            {
                insight::assertion(
                    sid.maxConcurrent==2,
                    "expected b and c to be computed in parallel (max. concurrency %d)",
                    int(sid.maxConcurrent) );
            }
            sid.throwIfIncomplete();

            auto t=sid.reportedSupplementQuantities();
            insight::assertion(t.size()==3, "expected 3 reported quantities");
            insight::assertion(boost::get<double>(t.at("c").value)==3., "unexpected reported value");
        }

        {
            cout<<"== failure in b"<<endl;
            DiamondSID sid(true);
            sid.computeAll();
            insight::assertion(!sid.complete(), "expected incomplete");
            insight::assertion(sid.errors().size()==2, "expected b and d to fail, got %d errors", int(sid.errors().size()));
            insight::assertion(sid.rootErrors().size()==1, "expected one root error");
            insight::assertion(sid.rootErrors()[0].first=="b", "expected root error in b");

            // independent quantities are available
            insight::assertion(sid.c_.ok() && sid.c_==3., "c should be available");
            insight::assertion(sid.e_.ok(), "e should be available");
            insight::assertion(!sid.d_.ok(), "d should have failed");

            auto msg=expectThrow([&]() { double v=sid.d_; (void)v; });
            cout<<"access to d: "<<msg<<endl;
            insight::assertion(
                msg.find("\"b\"")!=std::string::npos && msg.find("b is broken")!=std::string::npos,
                "error message of d should name the root cause" );

            try
            {
                double v=sid.d_; (void)v;
            }
            catch (const SupplementedQuantityError& e)
            {
                insight::assertion(e.isDependencyFailure(), "expected dependency failure");
                insight::assertion(e.rootQuantity()=="b", "expected root quantity b");
            }

            msg=expectThrow([&]() { sid.throwIfIncomplete(); });
            cout<<"aggregated: "<<msg<<endl;
            insight::assertion(msg.find("b is broken")!=std::string::npos, "aggregated message incomplete");

            auto t=sid.reportedSupplementQuantities();
            insight::assertion(
                boost::get<supplementedInputDataBase::ReportedError>(&t.at("b").value)!=nullptr,
                "expected error in table" );
            insight::assertion(boost::get<double>(t.at("c").value)==3., "unexpected reported value");
        }

        {
            cout<<"== on demand, without launch"<<endl;
            DiamondSID sid(false);
            auto t=sid.reportedSupplementQuantities();
            insight::assertion(
                boost::get<std::string>(t.at("b").value)=="(computing...)",
                "table must not trigger computation" );
            insight::assertion(fabs(sid.d_-5.)<1e-10, "unexpected value of d");
            insight::assertion(sid.complete()==false, "e not yet computed");
            sid.computeAll();
            insight::assertion(sid.complete(), "expected complete");
        }

        {
            cout<<"== long chain"<<endl;
            int n=4*std::max<int>(1, boost::thread::hardware_concurrency());
            ChainSID sid(n);
            sid.computeAll();
            insight::assertion(sid.complete(), "chain incomplete");
            insight::assertion(sid.q_[n-1]==n-1, "unexpected chain value");
        }

        {
            cout<<"== cancellation"<<endl;
            DiamondSID sid(false);
            sid.launchAll();
            sid.cancelDeferredComputations();
            // whatever was interrupted is reported as error, nothing hangs
            cout<<"errors after cancel: "<<sid.errors().size()<<endl;
        }

        {
            cout<<"== interrupted while waiting"<<endl;
            DiamondSID sid(false);
            boost::thread t([&sid]()
            {
                try { sid.computeAll(); }
                catch (const boost::thread_interrupted&) {}
            });
            boost::this_thread::sleep_for(boost::chrono::milliseconds(50));
            t.interrupt();
            t.join();
            // the workers must still be found and stopped
            sid.cancelDeferredComputations();
            insight::assertion(
                sid.b_.status()!=SupplementedQuantityBase::Running
                && sid.c_.status()!=SupplementedQuantityBase::Running,
                "no computation may run after cancellation" );
        }

        {
            cout<<"== cyclic dependency"<<endl;
            CyclicSID sid;
            auto msg=expectThrow([&]() { sid.throwIfIncomplete(); });
            cout<<msg<<endl;
            insight::assertion(msg.find("cyclic")!=std::string::npos, "expected cycle detection");
        }

        {
            cout<<"== lazy progress actions"<<endl;
            RecordingDisplayer rd;
            {
                auto root=rd.forkNewAction(1, "root");
                insight::assertion(rd.wasCreated("root"), "root action has to be displayed");

                {
                    auto unused=root->forkNewLazyAction(1, "unused");
                }
                insight::assertion(!rd.wasCreated("root/unused"), "unused lazy action must not be displayed");

                auto lazy=root->forkNewLazyAction(1, "lazy");
                auto inner=lazy->forkNewLazyAction(1, "inner");
                insight::assertion(!rd.wasCreated("root/lazy"), "lazy action displayed before first report");

                inner->message("working");
                insight::assertion(
                    rd.wasCreated("root/lazy") && rd.wasCreated("root/lazy/inner"),
                    "first report has to start the action and its lazy parents" );
                {
                    std::lock_guard<std::mutex> l(rd.m);
                    auto ip=std::find(rd.created.begin(), rd.created.end(), "root/lazy");
                    auto ic=std::find(rd.created.begin(), rd.created.end(), "root/lazy/inner");
                    insight::assertion(ip<ic, "parent has to be displayed before child");
                }
                inner.reset();
                lazy.reset();

                // concurrent forking and destruction of children of the same parent
                std::vector<std::unique_ptr<boost::thread> > threads;
                for (int t=0; t<20; ++t)
                {
                    threads.push_back(std::make_unique<boost::thread>([root,t]()
                    {
                        for (int k=0; k<200; ++k)
                        {
                            auto c=root->forkNewLazyAction(1, "t"+std::to_string(t));
                            if (k%2) c->stepUp();
                        }
                    }));
                }
                for (auto& t: threads) t->join();
            }
            insight::assertion(rd.allFinished(), "all displayed actions have to be finished");
        }

        {
            cout<<"== progress display of deferred quantities"<<endl;
            RecordingDisplayer rd;
            {
                DiamondSID sid(false);
                sid.computeAll(rd.forkNewAction(1, "input"));
            }
            std::set<std::string> created(rd.created.begin(), rd.created.end());
            for (const auto& c: created) cout<<"  displayed: "<<c<<endl;
            insight::assertion(
                created==std::set<std::string>({"input", "input/c"}),
                "only the overall progress and quantities reporting progress themselves"
                " shall be displayed (got %d displays)", int(created.size()) );
            insight::assertion(
                fabs(rd.lastValue.at("input")-1.)<1e-10,
                "overall progress has to be completed (is %g)", rd.lastValue.at("input") );
            insight::assertion(rd.allFinished(), "all displayed actions have to be finished");
        }

        {
            cout<<"== warnings and errors of the input data"<<endl;

            // callback on the dispatcher of this thread (top of the chain, like in the GUI)
            std::mutex m;
            std::vector<std::pair<std::string,bool> > seen; // message, recorded
            int cbid = WarningDispatcher::getCurrent().addIssueCallback(
                [&](const insight::Exception& w)
                {
                    std::lock_guard<std::mutex> l(m);
                    seen.push_back({w.message(), WarningDispatcher::currentIssueIsRecorded()});
                });

            {
                WarningSID sid;
                sid.computeAll();
                for (const auto& i: sid.issues())
                    cout<<"  "<<(i.severity==InputDataIssue::Error?"E ":"W ")<<i.source<<": "<<i.message<<endl;

                auto iss=sid.issues();
                auto has=[&](InputDataIssue::Severity sev, const std::string& src, const std::string& msg)
                {
                    return std::any_of(iss.begin(), iss.end(), [&](const InputDataIssue& i)
                    { return i.severity==sev && i.source==src && i.message.find(msg)!=std::string::npos; });
                };
                insight::assertion(iss.size()==3, "expected 3 issues, got %d", int(iss.size()));
                insight::assertion(has(InputDataIssue::Warning, "warns", "questionable"), "warning of quantity missing");
                insight::assertion(has(InputDataIssue::Warning, "fails", "about to fail"), "warning of failing quantity missing");
                insight::assertion(has(InputDataIssue::Error, "fails", "broken input"), "error missing");

                sid.recordWarning("input data", "explicit");
                insight::assertion(sid.issues().size()==4, "explicitly recorded warning missing");
            }

            // a warning outside of any recorder
            insight::Warning("unrelated warning");

            WarningDispatcher::getCurrent().removeIssueCallback(cbid);

            std::lock_guard<std::mutex> l(m);
            insight::assertion(seen.size()==3, "all warnings have to be dispatched as usual (got %d)", int(seen.size()));
            for (const auto& w: seen)
            {
                bool shouldBeRecorded = w.first!="unrelated warning";
                insight::assertion(
                    w.second==shouldBeRecorded,
                    "wrong recorded flag for warning \"%s\"", w.first.c_str() );
            }

            // nested recorders: only the innermost one receives
            std::vector<std::string> outer, inner;
            {
                ScopedWarningRecorder ro([&](const insight::Exception& w) { outer.push_back(w.message()); });
                insight::Warning("to outer");
                {
                    ScopedWarningRecorder ri([&](const insight::Exception& w) { inner.push_back(w.message()); });
                    insight::Warning("to inner");
                }
                insight::Warning("to outer again");
            }
            insight::assertion(
                outer==std::vector<std::string>({"to outer", "to outer again"})
                && inner==std::vector<std::string>({"to inner"}),
                "nested recorders" );
        }

        {
            cout<<"== directly assigned value"<<endl;
            Supplemented<double> v = immediateValue(2.);
            insight::assertion(v.ok() && v==2., "direct value");
            Supplemented<double> u;
            insight::assertion(!u.ok(), "undefined value");
            expectThrow([&]() { double x=u; (void)x; });

            // intended immediate assignment
            u.setImmediate(5.);
            insight::assertion(u.hasImmediateValue() && u==5., "setImmediate");
            u <<= 6.;
            insight::assertion(u.hasImmediateValue() && u==6., "operator<<=");

            // replaces a deferred quantity
            DiamondSID sid(false);
            Supplemented<double> w = sid.e_;
            insight::assertion(!w.hasImmediateValue(), "expected deferred value");
            w <<= 7.;
            insight::assertion(
                w.hasImmediateValue() && w==7.
                && sid.e_.status()==SupplementedQuantityBase::Pending,
                "immediate assignment has to replace the deferred quantity without computing it" );
        }

        {
            cout<<"== lazy arithmetic"<<endl;

            // result types
            static_assert(std::is_same<
                decltype(immediateValue(1)*immediateValue(2.)),
                Supplemented<double> >::value, "int*double" );
            static_assert(std::is_same<
                decltype(2*immediateValue(1)), Supplemented<int> >::value, "int*int" );
            static_assert(std::is_same<
                decltype(DiamondSID(false).b_), Supplemented<double> >::value,
                "deferred returning a Supplemented expression" );

            // directly assigned operands: immediate result
            Supplemented<double> x = immediateValue(3.), y = immediateValue(4.);
            auto z = -x + 2.*y/4 - 1;
            insight::assertion(z.hasImmediateValue(), "expected immediate value");
            insight::assertion(fabs(z-(-2.))<1e-12, "unexpected value %g", double(z));

            // deferred operands: nothing is computed until access
            {
                DiamondSID sid(false);
                Supplemented<double> c = 2.*sid.a_ + sid.b_;
                insight::assertion(!c.hasImmediateValue(), "expected deferred value");
                insight::assertion(
                    sid.a_.status()==SupplementedQuantityBase::Pending
                    && sid.b_.status()==SupplementedQuantityBase::Pending
                    && c.status()==SupplementedQuantityBase::Pending,
                    "nothing may be computed when building the expression" );
                cout<<"  name: "<<c.name()<<endl;
                insight::assertion(c.name()=="((2*a)+b)", "unexpected name %s", c.name().c_str());
                insight::assertion(fabs(c-4.)<1e-12, "unexpected value %g", double(c));
                insight::assertion(sid.b_.status()==SupplementedQuantityBase::Done, "b should be done");

                // operands available: evaluated immediately
                sid.c_.get();
                auto d = sid.b_*sid.c_;
                insight::assertion(d.hasImmediateValue() && d==6., "expected immediate 6");
            }

            // status() evaluates without waiting, once the operands are finished
            {
                DiamondSID sid(false);
                auto c = sid.c_ - sid.e_;
                insight::assertion(c.status()==SupplementedQuantityBase::Pending, "expected pending");
                sid.computeAll();
                insight::assertion(c.status()==SupplementedQuantityBase::Done, "expected done after computeAll");
                insight::assertion(c==-7., "unexpected value %g", double(c));
            }

            // errors of operands propagate
            {
                DiamondSID sid(true);
                auto f = sid.d_*2.;
                try
                {
                    double v=f; (void)v;
                    throw insight::Exception("expected failure");
                }
                catch (const SupplementedQuantityError& e)
                {
                    cout<<"  "<<e.what()<<endl;
                    insight::assertion(e.isDependencyFailure(), "expected dependency failure");
                    insight::assertion(e.rootQuantity()=="b", "expected root quantity b, got %s", e.rootQuantity().c_str());
                }
                insight::assertion(f.status()==SupplementedQuantityBase::Failed, "expected failed");
                insight::assertion(bool(f.error()), "expected error");
            }

            // plain operands, which convert implicitly to arithmetic types
            // (like parameter values): the expression stays lazy
            {
                struct ParameterLike
                {
                    double value;
                    operator const double&() const { return value; }
                };
                static_assert(detail::isPlainArithmetic<ParameterLike>::value, "ParameterLike");
                static_assert(!detail::isPlainArithmetic<Supplemented<double> >::value, "Supplemented is not plain");
                static_assert(!detail::isPlainArithmetic<std::string>::value, "string is not arithmetic");

                ParameterLike n{3.};
                DiamondSID sid(false);
                Supplemented<double> t = sid.b_ * n;
                Supplemented<double> t2 = n * sid.b_ - n;
                insight::assertion(
                    !t.hasImmediateValue() && !t2.hasImmediateValue()
                    && sid.b_.status()==SupplementedQuantityBase::Pending,
                    "expression with a parameter-like operand has to stay lazy" );
                insight::assertion(fabs(t-6.)<1e-12, "unexpected value %g", double(t));
                insight::assertion(fabs(t2-3.)<1e-12, "unexpected value %g", double(t2));
            }

            // named constraints
            {
                cout<<"== constraints"<<endl;
                auto ids=[](const InputDataIssueList& l)
                {
                    std::set<std::string> r;
                    for (const auto& i: l) r.insert(i.id);
                    return r;
                };
                {
                    ConstraintSID sid(true, true, false);
                    sid.computeAll();
                    auto v=sid.constraintViolations();
                    insight::assertion(
                        ids(v)==std::set<std::string>({"test.a", "test.b", "test.geom"}),
                        "unexpected violations (%d)", int(v.size()) );
                    for (const auto& i: v)
                    {
                        if (i.id=="test.a")
                            insight::assertion(
                                i.blame==std::vector<std::string>({"x/y", "z"}) && i.message=="a is violated",
                                "blame/message of test.a" );
                        if (i.id=="test.geom")
                            insight::assertion(
                                i.blame==std::vector<std::string>({"geometry/L"}) && i.source=="geometry",
                                "blame/source of test.geom: %s", i.source.c_str() );
                    }
                    // issues: violations with id, the dependent quantity is not a root error
                    auto iss=sid.issues();
                    insight::assertion(ids(iss).count("test.geom") && ids(iss).count("test.a"),
                                       "issues carry the ids");
                    insight::assertion(fabs(sid.free_-2.)<1e-10, "independent quantity available");
                    auto what=expectThrow([&]() { sid.throwIfConstraintsViolated(); });
                    insight::assertion(what.find("[test.a]")!=std::string::npos
                                       && what.find("[test.geom]")!=std::string::npos,
                                       "message of ConstraintViolation: %s", what.c_str());
                    try
                    {
                        sid.throwIfConstraintsViolated();
                    }
                    catch (const ConstraintViolation& cv)
                    {
                        insight::assertion(cv.violates("test.b") && !cv.violates("test.c"),
                                           "violates() of the thrown exception");
                    }
                }
                {
                    ConstraintSID sid(false, false, true);
                    sid.computeAll();
                    insight::assertion(sid.constraintViolations().empty(),
                                       "waived and satisfied constraints: no violations");
                    sid.throwIfConstraintsViolated();
                    sid.throwIfIncomplete();
                }
                {
                    ConstraintSID sid(false, false, false);
                    insight::assertion(ids(sid.constraintViolations())==std::set<std::string>({"test.b"}),
                                       "not waived: test.b violated");
                }
                {
                    setenv("INSIGHT_SKIP_INPUT_VALIDATION", "1", 1);
                    insight::assertion(inputValidationBypassed(), "bypass by environment");
                    unsetenv("INSIGHT_SKIP_INPUT_VALIDATION");
                    insight::assertion(!inputValidationBypassed(), "no bypass by default");
                }
            }

            // arbitrary functions
            {
                DiamondSID sid(false);
                auto m = supplementedApply(
                    "max",
                    [](double a, double b) { return std::max(a,b); },
                    sid.b_, sid.c_ );
                insight::assertion(m.status()==SupplementedQuantityBase::Pending, "expected pending");
                insight::assertion(m==3., "unexpected max %g", double(m));
            }
        }
    }
    catch (const std::exception& e)
    {
        cerr<<e.what()<<endl;
        return -1;
    }

    return 0;
}
