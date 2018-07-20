#ifndef RENDERING_GL_GLPROFILER_H_
#define RENDERING_GL_GLPROFILER_H_

#include <glbinding/gl/types.h>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#define GLRENDERER_PROFILE_NONE 0
#define GLRENDERER_PROFILE_CPU 1
#define GLRENDERER_PROFILE_CPU_AND_GPU 2

#define GLRENDERER_PROFILE_MODE GLRENDERER_PROFILE_NONE
//#define GLRENDERER_PROFILE_MODE GLRENDERER_PROFILE_CPU
//#define GLRENDERER_PROFILE_MODE GLRENDERER_PROFILE_CPU_AND_GPU

namespace Rendering {
namespace GL {

class GLTimerQuery {
 public:
  GLTimerQuery();
  ~GLTimerQuery();

  void start();
  void end();
  float getElapsed();

 private:
  gl::GLuint _query[2];
};

class GLProfiler : public std::enable_shared_from_this<GLProfiler> {
 public:
  using clock_t = std::chrono::high_resolution_clock;
  using time_point_t = clock_t::time_point;
  using duration_t = std::chrono::duration<double, std::ratio<1, 1000>>;  // milliseconds

  // Contains information about a profiler section
  typedef struct query_pair_t {
    unsigned int queries[2];
  } query_pair;

  // Slices hold data for the profile slice (slice is typically a 'frame'
  // but can be any 'step' in a repeated process.) This ends up being
  // a row when outputting data files.
  typedef struct Slice_t {
    double calls = 1.0;
    double totalTime = 0.0;
    double wastedTime = 0.0;
    unsigned long long int totalGLQueryTime = 0;
    double glQueryTimeMS = 0.0;
  } Slice;

  // Sections are the stretches of code being timed. They can be bracketed
  // by scope or manually controlled blocks
  typedef struct Section_t {
    int id;
    int parentSectionID;
    int level;
    std::string name;

    time_point_t startTime;
    std::vector<Slice> slices;

    // GL
    bool profileGL = false;
    std::vector<query_pair> queriesGL[2];
  } Section;

  using SectionPtr = std::shared_ptr<Section_t>;

  // Information about a level of profiling
  typedef struct Level_t {
    std::vector<SectionPtr> sections;
    int currentSection;
  } Level;

  // Scoped sections create a section updater which handles accumulating
  // time for the section upon leaving scope
  class SectionUpdater {
   public:
    SectionUpdater(std::shared_ptr<GLProfiler> p, SectionPtr s);
    ~SectionUpdater();

    SectionUpdater() = delete;
    SectionUpdater(const SectionUpdater&) = delete;
    SectionUpdater& operator=(const SectionUpdater&) = delete;

    SectionPtr getSection() { return _pSection; }

   private:
    std::shared_ptr<GLProfiler> _pGLProfiler;
    SectionPtr _pSection;
  };

 public:
  GLProfiler(const std::string& name, bool profileGL = false);
  ~GLProfiler() = default;

  std::unique_ptr<SectionUpdater> scopedSection(const std::string& name,
                                                bool profileGL = false);
  // TODO: manual section with Enter/Leave
  void accumulateSection(SectionPtr pSection, bool isLeavingScope);

  // wait until GL queries have completed
  void collectGLQueryResults();

  void incrementSlice();

  void reset();
  const std::string& generateReport();

  void saveCSVFile(const std::string& filename) const;
  void saveXMLSpreadsheet(const std::string& filename) const;

  GLProfiler() = delete;
  GLProfiler(const GLProfiler&) = delete;
  const GLProfiler& operator=(const GLProfiler&) = delete;

 protected:
  // list of all levels
  std::vector<Level> sLevels;
  int currentLevel = -1;

  // space displacement for dump string formatting
  int sDisp = 0;

  unsigned int sBackBuffer = 0;
  unsigned int sFrontBuffer = 1;

  // Puts the profile result in sDump
  void dumpLevels(int level, int parent, int slice, double calls);
  // Creates a new section
  SectionPtr createSection(const std::string& name, time_point_t w, bool profileGL);
  // returns the index of a section
  SectionPtr findSection(const std::string& name);
  // updates the times in a section
  SectionPtr updateSection(SectionPtr, time_point_t w);

 private:
  std::string _sName;
  bool _profileGL = false;

  std::string _sReport;
  int _currentSlice = 0;
};

#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_NONE
#define GLRENDERER_PROFILE(profiler, name)
#define GLRENDERER_PROFILE_GL(profiler, name)
#elif GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU
#define GLRENDERER_PROFILE(profiler, name) \
  auto __profile_section = profiler->scopedSection(name)
#define GLRENDERER_PROFILE_GL(profiler, name) \
  auto __profile_section = profiler->scopedSection(name)
#elif GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
#define GLRENDERER_PROFILE(profiler, name) \
  auto __profile_section = profiler->scopedSection(name)
#define GLRENDERER_PROFILE_GL(profiler, name) \
  auto __profile_section_gl = profiler->scopedSection(name, true)
#endif  //

}  // namespace GL
}  // namespace Rendering
#endif  // RENDERING_GL_GLPROFILER_H_
