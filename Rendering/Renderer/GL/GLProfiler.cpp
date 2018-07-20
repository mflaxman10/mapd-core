#include <glbinding/gl/gl.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "GLProfiler.h"
#include "XMLWriter.h"

using namespace gl;

namespace Rendering {
namespace GL {

GLTimerQuery::GLTimerQuery() {
  glGenQueries(2, _query);
  glQueryCounter(_query[0], GL_TIMESTAMP);
}

GLTimerQuery::~GLTimerQuery() {
  glDeleteQueries(2, _query);
}

void GLTimerQuery::start() {
  glQueryCounter(_query[0], GL_TIMESTAMP);
}

void GLTimerQuery::end() {
  glQueryCounter(_query[1], GL_TIMESTAMP);
}

float GLTimerQuery::getElapsed() {
  int done = 0;
  GLuint64 timerStart, timerEnd;
  while (!done) {
    glGetQueryObjectiv(_query[1], GL_QUERY_RESULT_AVAILABLE, &done);
  }
  glGetQueryObjectui64v(_query[0], GL_QUERY_RESULT, &timerStart);
  glGetQueryObjectui64v(_query[1], GL_QUERY_RESULT, &timerEnd);

  return (timerEnd - timerStart) / 1000000.0f;
}

GLProfiler::GLProfiler(const std::string& name, bool profileGL)
    : _sName(name), _profileGL(profileGL) {}

std::unique_ptr<GLProfiler::SectionUpdater> GLProfiler::scopedSection(
    const std::string& name,
    bool profileGL) {
  currentLevel++;

  time_point_t w = clock_t::now();
  std::shared_ptr<Section> pSection;

  // create new level
  if (currentLevel == static_cast<int>(sLevels.size())) {
    Level l;
    l.currentSection = -1;
    sLevels.emplace_back(l);
    pSection = createSection(name, w, profileGL);
    // store the size of the largest section name
    auto aux = (int)name.size();
    if (aux > sDisp) {
      sDisp = aux;
    }
  } else {
    // search for name and parent
    auto found = findSection(name);
    if (found != nullptr) {
      pSection = updateSection(found, w);
    } else {
      // create new section inside current level
      pSection = createSection(name, w, profileGL);
      // store the size of the largest section name
      // for report formatting purposes
      auto aux = static_cast<int>(name.size());
      if (aux > sDisp) {
        sDisp = aux;
      }
    }
  }
  auto pUpdater = std::make_unique<SectionUpdater>(shared_from_this(), pSection);
  return pUpdater;
}

GLProfiler::SectionUpdater::SectionUpdater(std::shared_ptr<GLProfiler> p,
                                           GLProfiler::SectionPtr s)
    : _pGLProfiler(p), _pSection(s) {}

GLProfiler::SectionUpdater::~SectionUpdater() {
  _pGLProfiler->accumulateSection(_pSection, true);
}

void GLProfiler::accumulateSection(std::shared_ptr<Section> pSection,
                                   bool isLeavingScope) {
  auto t = clock_t::now();
  if (pSection->profileGL) {
    glQueryCounter(
        pSection->queriesGL[sBackBuffer][pSection->queriesGL[sBackBuffer].size() - 1]
            .queries[1],
        GL_TIMESTAMP);
  }
  // measure time wasted waiting for queries
  pSection->slices[_currentSlice].wastedTime += duration_t(clock_t::now() - t).count();
  pSection->slices[_currentSlice].totalTime +=
      duration_t(t - pSection->startTime).count();

  if (isLeavingScope) {
    currentLevel--;
  }
}

GLProfiler::SectionPtr GLProfiler::createSection(const std::string& name,
                                                 time_point_t w,
                                                 bool profileGL) {
  auto pSection = std::make_shared<Section>();
  sLevels[currentLevel].currentSection++;

  pSection->id = sLevels[currentLevel].currentSection;
#if RENDERER_PROFILE_MODE == RENDERER_PROFILE_CPU_AND_GPU
  pSection->profileGL = profileGL;
#else
  pSection->profileGL = false;
#endif
  pSection->parentSectionID =
      (currentLevel > 0 ? sLevels[currentLevel - 1].currentSection : -1);
  pSection->name = name;

  if (profileGL) {
    query_pair p;
    glGenQueries(2, p.queries);
    glQueryCounter(p.queries[0], GL_TIMESTAMP);
    pSection->queriesGL[sBackBuffer].push_back(p);
  }

  pSection->startTime = clock_t::now();
  pSection->slices.resize(_currentSlice + 1);
  pSection->slices[_currentSlice].wastedTime =
      duration_t(pSection->startTime - w).count();
  sLevels[currentLevel].sections.emplace_back(pSection);
  return pSection;
}

GLProfiler::SectionPtr GLProfiler::findSection(const std::string& name) {
  int parent_id = (currentLevel == 0 ? -1 : sLevels[currentLevel - 1].currentSection);
  const Level& l = sLevels[currentLevel];

  for (const auto& section : l.sections) {
    if ((name == section->name) && (parent_id == section->parentSectionID)) {
      return section;
    }
  }

  return nullptr;
}

// Update existing profile section with new start time and increment call count
GLProfiler::SectionPtr GLProfiler::updateSection(SectionPtr pSection, time_point_t w) {
  pSection->slices[_currentSlice].calls += 1;
  sLevels[currentLevel].currentSection = pSection->id;

  if (pSection->profileGL) {
    query_pair p;
    glGenQueries(2, p.queries);
    glQueryCounter(p.queries[0], GL_TIMESTAMP);
    pSection->queriesGL[sBackBuffer].push_back(p);
  }
  pSection->startTime = clock_t::now();
  pSection->slices[_currentSlice].wastedTime +=
      duration_t(pSection->startTime - w).count();
  return pSection;
}

// Resize the slice vectors in bulk to simplify code that reads/writes them
// during time measurement
void GLProfiler::incrementSlice() {
  _currentSlice++;
  for (const auto& sLevel : sLevels) {
    for (const auto& section : sLevel.sections) {
      section->slices.resize(_currentSlice + 1);
    }
  }
}

void GLProfiler::reset() {
  for (auto& sLevel : sLevels) {
    for (const auto& section : sLevel.sections) {
      for (auto iq : section->queriesGL[0]) {
        glDeleteQueries(2, iq.queries);
      }
      for (auto iq : section->queriesGL[1]) {
        glDeleteQueries(2, iq.queries);
      }

      // TODO: slices ??
    }
    sLevel.sections.clear();
  }
  sLevels.clear();
}

void GLProfiler::collectGLQueryResults() {
#if RENDERER_PROFILE_MODE == RENDERER_PROFILE_CPU_AND_GPU
  //	unsigned long long int aux = 0;
  for (const auto& sLevel : sLevels) {
    for (const SectionPtr& pSection : sLevel.sections) {
      Slice& slice = pSection->slices[_currentSlice];

      if (pSection->profileGL) {
        slice.totalGLQueryTime = 0;
        // slice.glQueryTimeMS = 0.0;
        unsigned long long int aux = 0;

        for (auto& j : pSection->queriesGL[sFrontBuffer]) {
          GLuint64 timeStart = 0;
          GLuint64 timeEnd = 0;
          glGetQueryObjectui64v(j.queries[0], GL_QUERY_RESULT, &timeStart);
          glGetQueryObjectui64v(j.queries[1], GL_QUERY_RESULT, &timeEnd);
          aux += (timeEnd - timeStart);
          glDeleteQueries(2, j.queries);
        }
        slice.totalGLQueryTime += aux;
        slice.glQueryTimeMS += (static_cast<double>(aux) / 1000000.0);
        pSection->queriesGL[sFrontBuffer].clear();
      }
    }
  }
  // SWAP QUERY BUFFERS
  if (sBackBuffer) {
    sBackBuffer = 0;
    sFrontBuffer = 1;
  } else {
    sBackBuffer = 1;
    sFrontBuffer = 0;
  }
#endif
}

//
// Report generation
//

const int level_indent = 2;
// Builds a string, sDump, with the profile report for the current slice
const std::string& GLProfiler::generateReport() {
#if GLRENDERER_PROFILE_MODE != GLRENDERER_PROFILE_NONE
  int indent = static_cast<int>(sLevels.size()) * level_indent + sDisp;
  char saux[100];

  constexpr char t1[] = "Name";
  constexpr char t2[] = "#c";
  //	constexpr char t3[]="#tc";
  constexpr char t4[] = "CPU(ms)";
#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
  constexpr char t41[] = "GPU(ms)";
#endif
  constexpr char t5[] = "waste";

  _sReport = "";
#if GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU_AND_GPU
  snprintf(saux, 100, "%-*s  %s  %s  %s   %s\n", indent + 4, t1, t2, t4, t41, t5);
#elif GLRENDERER_PROFILE_MODE == GLRENDERER_PROFILE_CPU
  snprintf(saux, 100, "%-*s  %s  %s   %s\n", indent + 4, t1, t2, t4, t5);
#endif
  _sReport += saux;
  snprintf(saux, 100, " ---- %*s\n", indent + 31, "---------------------------------");
  _sReport += saux;

  dumpLevels(0, -1, _currentSlice, sLevels[0].sections[0]->slices[_currentSlice].calls);
#else
  _sReport = "";
#endif

  return _sReport;
}

// private method to recursively
// build the profile report
void GLProfiler::dumpLevels(int level_index,
                            int parent_section_index,
                            int slice_index,
                            double calls) {
  //	char a[2] = "";
  char str1[200];
  char str2[2000];

  auto total_levels = static_cast<int>(sLevels.size());
  const Level& level = sLevels[level_index];
  int section_index = 0;
  for (auto its = level.sections.cbegin(); its != level.sections.cend();
       ++its, ++section_index) {
    SectionPtr pSection = (*its);
    const Slice& slice = pSection->slices[slice_index];

    if (level_index == 0) {
      calls = pSection->slices[_currentSlice].calls;
    }

    // TODO: add meaningful comment describing name logic
    if ((parent_section_index == -1) ||
        (pSection->parentSectionID == parent_section_index)) {
#ifdef WIN32
      snprintf(
          str1, 200, "%#*s%s", level_index * level_indent, " ", pSection->name.c_str());
#else
      snprintf(str1, 200, "%s", pSection->name.c_str());
#endif
      if (pSection->profileGL) {
        snprintf(str2,
                 2000,
                 "%-*s %5.0f %8.2f %8.2f %8.2f\n",
                 sDisp + total_levels * level_indent + 2,
                 str1,
                 (float)(slice.calls / calls),
                 (float)(slice.totalTime / calls),
                 //(slice.totalGLQueryTime/(1000000.0 /* calls*/)),
                 (float)(slice.glQueryTimeMS / calls),
                 (float)(slice.wastedTime / calls));
      } else {
        snprintf(str2,
                 2000,
                 "%-*s %5.0f %8.2f %8.2f\n",
                 sDisp + total_levels * level_indent + 2,
                 str1,
                 (float)(slice.calls / calls),
                 (float)(slice.totalTime / calls),
                 (float)(slice.wastedTime / calls));
      }

      _sReport += str2;

      if (level_index + 1 < total_levels) {
        dumpLevels(level_index + 1, section_index, slice_index, calls);
      }
    }
  }
}

//
// Report file output
//
template <typename T>
std::string toString(T value) {
  std::ostringstream s;
  s << value;
  return s.str();
}

// TODO: section/slice iteration calling functor / lambda
void GLProfiler::saveCSVFile(const std::string& filename) const {
  // 	std::ofstream file;
  // 	file.open(filename);
  // 	std::ostream& str = file;
  std::ostream& str = std::cout;

  for (const auto& sLevel : sLevels) {
    for (const auto& section : sLevel.sections) {
      str << section->name << ",";
    }
  }
  str << std::endl;

  for (int slice_id = 0; slice_id <= _currentSlice; slice_id++) {
    for (const auto& sLevel : sLevels) {
      for (const auto& section : sLevel.sections) {
        str << section->slices[slice_id].glQueryTimeMS << ",";
      }
    }
    str << std::endl;
  }
}

void GLProfiler::saveXMLSpreadsheet(const std::string& filename) const {
  std::ofstream file;
  // file.open("test_saved_xml_spreadsheet.xml");
  file.open(filename);
  std::cout << "Saving XML spreadsheet: " << filename << std::endl;
  XMLWriter writer(file);

  writer.openElt("Workbook")
      .attr("xmlns", "urn:schemas-microsoft-com:office:spreadsheet");
  writer.setPrefix("ss:");
  // styles
  writer.openElt("Styles");
  // style - accent 1
  writer.openElt("Style").attr("ID", "s40").attr("Name", "40% - Accent1");
  writer.openElt("Font")
      .attr("FontName", "Calibri")
      .attr("Family", "Swiss")
      .attr("Size", "11")
      .attr("Color", "#000000")
      .closeElt();
  writer.openElt("Interior").attr("Color", "#B4C6E7").attr("Pattern", "Solid").closeElt();
  writer.closeElt();
  // style - accent 2
  writer.openElt("Style").attr("ID", "s44").attr("Name", "40% - Accent2");
  writer.openElt("Font")
      .attr("FontName", "Calibri")
      .attr("Family", "Swiss")
      .attr("Size", "11")
      .attr("Color", "#000000")
      .closeElt();
  writer.openElt("Interior").attr("Color", "#F8CBAD").attr("Pattern", "Solid").closeElt();
  writer.closeElt();
  // style - header
  writer.openElt("Style").attr("ID", "s63").attr("Parent", "s40");
  writer.openElt("Borders");
  writer.openElt("Border")
      .attr("Position", "Bottom")
      .attr("LineStyle", "Continuous")
      .attr("Weight", "2")
      .attr("Color", "#BEA9DB")
      .closeElt();
  writer.closeElt();  // Borders
  writer.closeElt();  // Style
  // style - calculation
  writer.openElt("Style").attr("ID", "s65").attr("Parent", "s44");
  writer.openElt("Borders");
  writer.openElt("Border")
      .attr("Position", "Bottom")
      .attr("LineStyle", "Continuous")
      .attr("Weight", "1")
      .attr("Color", "#7F7F7F")
      .closeElt();
  writer.openElt("Border")
      .attr("Position", "Left")
      .attr("LineStyle", "Continuous")
      .attr("Weight", "1")
      .attr("Color", "#7F7F7F")
      .closeElt();
  writer.openElt("Border")
      .attr("Position", "Right")
      .attr("LineStyle", "Continuous")
      .attr("Weight", "1")
      .attr("Color", "#7F7F7F")
      .closeElt();
  writer.openElt("Border")
      .attr("Position", "Top")
      .attr("LineStyle", "Continuous")
      .attr("Weight", "1")
      .attr("Color", "#7F7F7F")
      .closeElt();
  writer.closeElt();  // Borders
  writer.closeElt();  // Style
  writer.closeElt();  // Styles

  // collect section names and count (for column headers)
  std::vector<std::string> cNames;
  for (const auto& sLevel : sLevels) {
    for (const auto& section : sLevel.sections) {
      if (section->profileGL) {
        cNames.emplace_back(section->name + std::string(" (CPU)"));
        cNames.emplace_back(section->name + std::string(" (GPU)"));
      } else {
        cNames.emplace_back(section->name);
      }
    }
  }
  // Worksheet
  writer.openElt("Worksheet").attr("Name", "Sheet1");
  writer.openElt("Table").attr("ExpandedColumnCount", toString(cNames.size() + 1));
  writer.attr("ExpandedRowCount", toString(_currentSlice + 4));

  // columns
  writer.openElt("Column")
      .attr("Index", "2")
      .attr("Width", "80.25")
      .attr("Span", toString(cNames.size() - 1))
      .closeElt();
  // 		for (int i = 0; i < (int)cNames.size(); i++) {
  // 			// TODO: autosize based on content
  // 			writer.openElt("Column").attr("Width", "80").closeElt();
  // 		}

  // add column label row (section names)
  writer.openElt("Row").attr("Height", "15.75").attr("StyleID", "s63");
  bool first_cell = true;
  for (const auto& name : cNames) {
    writer.openElt("Cell");
    if (first_cell) {
      writer.attr("Index", "2");
      first_cell = false;
    }
    writer.openElt("Data", false).attr("Type", "String").content(name);
    writer.closeElt(false).closeElt(false);
  }
  writer.closeElt();  // Row

  // data
  for (int slice_id = 0; slice_id < _currentSlice; slice_id++) {
    writer.openElt("Row");
    first_cell = true;
    for (const auto& sLevel : sLevels) {
      for (const auto& section : sLevel.sections) {
        writer.openElt("Cell");
        if (first_cell) {
          writer.attr("Index", "2");
          first_cell = false;
        }
        writer.openElt("Data", false).attr("Type", "Number");
        writer.content(toString(section->slices[slice_id].totalTime /
                                section->slices[slice_id].calls));
        writer.closeElt(false).closeElt(false);

        if (section->profileGL) {
          writer.openElt("Cell").openElt("Data", false).attr("Type", "Number");
          writer.content(toString(section->slices[slice_id].glQueryTimeMS /
                                  section->slices[slice_id].calls));
          writer.closeElt(false).closeElt(false);
        }
      }
    }
    writer.closeElt();  // Row;
  }

  // formulas
  std::ostringstream strAvg;
  strAvg << "=AVERAGE(R[-" << (_currentSlice + 1) << "]C:R[-1]C)";

  writer.openElt("Row").attr("StyleID", "s65");
  writer.openElt("Cell").openElt("Data", false).attr("Type", "String").content("Average");
  writer.closeElt(false).closeElt(false);
  for (size_t i = 0; i < cNames.size(); i++) {
    writer.openElt("Cell").attr("Formula", strAvg.str()).closeElt(false);
  }
  writer.closeElt();  // Row

  std::ostringstream strStdDev;
  strStdDev << "=STDEV(R[-" << (_currentSlice + 1) << "]C:R[-1]C)";
  writer.openElt("Row").attr("StyleID", "s65");
  writer.openElt("Cell").openElt("Data", false).attr("Type", "String").content("StdDev");
  writer.closeElt(false).closeElt(false);
  for (size_t i = 0; i < cNames.size(); i++) {
    writer.openElt("Cell").attr("Formula", strStdDev.str()).closeElt(false);
  }
  writer.closeElt();  // Row

  writer.closeElt();  // Table

  writer.setPrefix("");
  writer.openElt("WorksheetOptions")
      .attr("xmlns", "urn:schemas-microsoft-com:office:excel");
  writer.emptyElt("Selected");
  writer.emptyElt("FreezePanes");
  writer.emptyElt("FrozenNoSplit");
  writer.openElt("SplitHorizontal").content("1").closeElt();
  writer.openElt("TopRowBottomPane").content("1").closeElt();
  writer.closeElt();  // WorksheetOptions
  writer.closeElt();  // Worksheet
  writer.setPrefix("");
  writer.closeElt();  // Workbook
}

}  // namespace GL
}  // namespace Rendering
