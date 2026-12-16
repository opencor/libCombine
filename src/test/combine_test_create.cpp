#include "catch.hpp"

#include <zipper/zipper.h>
#include <zipper/unzipper.h>
#include <zipper/tools.h>

#include <combine/combinearchive.h>
#include <combine/knownformats.h>
#include <omex/CaOmexManifest.h>
#include <omex/CaReader.h>
#include <omex/CaWriter.h>

#include <vector>
#include <fstream>
#include <ostream>
#include <sstream>
#include <string>
#include <map>
#include <cstdlib>

LIBCOMBINE_CPP_NAMESPACE_USE
using namespace zipper;

/**
 * Tries to find the test file in the srcdir environment variable.
 *
 * @param fileName the filename relative to this tests srcdir
 *        environment variable.
 *
 * If the filename cannot be found, the test from which this function
 * is called will fail.
 *
 * @return the full path to the test file
 */
std::string getTestFile(const std::string& fileName)
{
  std::stringstream str;
  char* srcDir = getenv("srcdir");
  
  if (srcDir != NULL) str << srcDir;
  else str << ".";

  str << "/" << fileName;
  std::string fullName = str.str();

  if (!checkFileExists(fullName))
  {
    FAIL("The test file '" << fileName << "' could not be found. please specify the 'srcdir' environment variable. The full path tried was: " << fullName);
  }

  return fullName;
}



SCENARIO("creating a new combine archive", "[combine]")
{
  GIVEN("a user creates a new archive")
  {
    CombineArchive archive;
    REQUIRE(archive.getManifest() == NULL);

    WHEN("a document is added")
    {
      archive.addFile(getTestFile("test-data/BorisEJB.xml"),
                      "./model/BorisEJB.xml",
                      "http://identifiers.org/combine.specifications/sbml");

      THEN("the file can be found in the archive")
      {
        REQUIRE(archive.getManifest() != NULL);
        REQUIRE(archive.getManifest()->getNumContents() == 1);
        CaContent* entry = archive.getManifest()->getContent(0);
        REQUIRE(entry != NULL);
        REQUIRE(entry->getLocation() == "./model/BorisEJB.xml");
        REQUIRE(entry->getFormat() == "http://identifiers.org/combine.specifications/sbml");
        REQUIRE(entry->isFormat("sbml"));
        REQUIRE(entry->getNumCrossRefs() == 0);

        CaCrossRef* ref = entry->createCrossRef();
        ref->setLocation("foo.xml");

        REQUIRE(entry->getNumCrossRefs() == 1);
        REQUIRE(entry->getCrossRef(0) != NULL);
        REQUIRE(entry->getCrossRef(0)->getLocation() == "foo.xml");

        delete entry->removeCrossRef(0);

        std::string modelContent = archive.extractEntryToString("./model/BorisEJB.xml");
        REQUIRE(!modelContent.empty());

        AND_WHEN("metadata is added")
        {
          VCard creator;
          creator.setEmail("fbergman@caltech.edu");
          creator.setFamilyName("Bergmann");
          creator.setGivenName("Frank");
          creator.setOrganization("Caltech");

          Date current = OmexDescription::getCurrentDateAndTime();

          OmexDescription desc;
          desc.setAbout(".");
          desc.setDescription("great archive");
          desc.setCreated(current);
          desc.addModification(current);
          desc.addCreator(creator);

          REQUIRE(!archive.hasMetadataForLocation("."));
          archive.addMetadata(".", desc);

          THEN("the metadata is accessible")
          {

            OmexDescription desc2 = archive.getMetadataForLocation(".");
            REQUIRE(!desc2.isEmpty());
            REQUIRE(desc2.getAbout() ==".");
            REQUIRE(desc2.getDescription() == "great archive");
            REQUIRE(desc2.getCreated().getDateAsString() == current.getDateAsString());
            REQUIRE(desc2.getNumCreators() == 1);
            REQUIRE(!desc2.getCreator(0).isEmpty());


            AND_WHEN("the archive is saved")
            {
              // ensure that the file is not already present, and if so remove it
              if (checkFileExists("out.omex"))
                std::remove("out.omex");

              int numContent = archive.getManifest()->getNumContents();
              archive.writeToFile("out.omex");
              REQUIRE(numContent == archive.getManifest()->getNumContents());

              CombineArchive second;
              second.initializeFromArchive("out.omex");

              THEN("it can be loaded and the files are present.")
              {
                REQUIRE(second.getManifest() != NULL);
                REQUIRE(second.getManifest()->getNumContents() == 1);

                OmexDescription desc3 = archive.getMetadataForLocation(".");
                REQUIRE(!desc3.isEmpty());
                REQUIRE(desc3.getAbout() == ".");
                REQUIRE(desc3.getDescription() == "great archive");
                REQUIRE(desc3.getCreated().getDateAsString() == current.getDateAsString());
                REQUIRE(desc3.getNumCreators() == 1);
                REQUIRE(!desc3.getCreator(0).isEmpty());

                entry = second.getManifest()->getContent(0);
                REQUIRE(entry != NULL);
                REQUIRE(entry->getLocation() == "./model/BorisEJB.xml");
                REQUIRE(entry->getFormat() == "http://identifiers.org/combine.specifications/sbml");

                std::string modelContent = second.extractEntryToString("./model/BorisEJB.xml");
                REQUIRE(!modelContent.empty());

              }

              AND_WHEN("the archive is saved again")
              {
                if (checkFileExists("out2.omex"))
                  std::remove("out2.omex");
                REQUIRE(archive.writeToFile("out2.omex"));
                REQUIRE(checkFileExists("out2.omex"));
                REQUIRE(second.cleanUp());
                REQUIRE(archive.writeToFile("out2.omex"));

                REQUIRE(second.initializeFromArchive("out2.omex"));

                THEN("the numbers of entries are the same")
                {
                  REQUIRE(second.getManifest() != NULL);
                  REQUIRE(second.getManifest()->getNumContents() == 1);
                }
              }
            }
          }
        }
      }
    }
  }
}

SCENARIO("reading an existing archive", "[combine]")
{
  GIVEN("a user loads a file with unexpected metadata")
  {
    CombineArchive archive;
    REQUIRE(archive.getManifest() == NULL);
    REQUIRE(archive.initializeFromArchive(getTestFile("test-data/Smith_2004.omex")) == true);
    
    // try and extract the unrecognized data
    std::string annotation = archive.extractEntryToString("./model/smith_2004.rdf");
    REQUIRE(annotation.find("semsim:") != std::string::npos);
    
  }
}


SCENARIO("reading an archive with zero sized entries", "[combine]")
{
  GIVEN("a user loads a file with zero sized entries")
  {
    CombineArchive archive;
    REQUIRE(archive.getManifest() == NULL);
    REQUIRE(archive.initializeFromArchive(getTestFile("test-data/issue_59.omex")) == true);

    // remove file if existing 
    if (checkFileExists("sim.sedml"))
      std::remove("sim.sedml");
    
    THEN("the file is extracted as zero sized file")
    {
      // extract zero sized file
      archive.extractEntry("sim.sedml", ".");
      REQUIRE (checkFileExists("sim.sedml") == true);
      
      // remove it again
      std::remove("sim.sedml");
    }
  }
}

SCENARIO("creating a combine archive", "[combine]")
{
  CombineArchive archive;
  REQUIRE(archive.getManifest() == NULL);
 
  GIVEN("user adds invalid omex data")
  {
    OmexDescription desc;
    REQUIRE(desc.getAbout().empty());
    REQUIRE(desc.getDescription().empty());
    REQUIRE(desc.getCreators().size() == 0);

    THEN("it can not be added to the archive")
      {
        REQUIRE(archive.addMetadata("file", desc) == LIBCOMBINE_OPERATION_FAILED);
      }

    AND_WHEN("a description and created date is added it can be added")
    {
      desc.setDescription("some description");
      desc.setCreated(OmexDescription::getCurrentDateAndTime());
      REQUIRE(archive.addMetadata("file", desc) == LIBCOMBINE_OPERATION_SUCCESS);
    }
       
  }
}

TEST_CASE("known format starts with purl", "[combine]")
{
  std::string copasiFormat = KnownFormats::lookupFormat("copasi");
  REQUIRE(copasiFormat.find("http://purl.org/NET/mediatypes/") != std::string::npos);
  REQUIRE(KnownFormats::isFormat("copasi", "application/x-copasi"));
  REQUIRE(KnownFormats::isFormat("copasi", KnownFormats::PURL_MEDIATYPES_URL + "application/x-copasi"));
}

TEST_CASE("json is a known format", "[combine]")
{
  REQUIRE(KnownFormats::lookupFormat("json") == "http://purl.org/NET/mediatypes/application/json");
  REQUIRE(KnownFormats::guessFormat("simulation.json") == "http://purl.org/NET/mediatypes/application/json");
  REQUIRE(KnownFormats::isFormat("json", "http://purl.org/NET/mediatypes/application/json"));
}

TEST_CASE("don't trip over https", "[combine]")
{
  REQUIRE(KnownFormats::isFormat("copasi", "https://purl.org/NET/mediatypes/application/x-copasi"));
  REQUIRE(KnownFormats::isFormat("sbml", "https://identifiers.org/combine.specifications/sbml.level-2.version-1"));
}

SCENARIO("writing an archive to a buffer", "[combine]")
{
  GIVEN("an archive with no manifest")
  {
    CombineArchive archive;
    std::vector<unsigned char> buffer(1, 'x');

    THEN("it cannot be written to a buffer")
    {
      REQUIRE(archive.writeToBuffer(buffer) == false);
      REQUIRE(buffer.empty());
    }
  }

  GIVEN("a new archive with a file")
  {
    CombineArchive archive;
    archive.addFile(getTestFile("test-data/BorisEJB.xml"),
                    "./model/BorisEJB.xml",
                    "http://identifiers.org/combine.specifications/sbml",
                    true);

    WHEN("it is written to a buffer")
    {
      int numContent = archive.getManifest()->getNumContents();
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);
      REQUIRE(!buffer.empty());
      REQUIRE(numContent == archive.getManifest()->getNumContents());

      THEN("it can be loaded from that buffer and the file is present")
      {
        CombineArchive second;
        REQUIRE(second.initializeFromBuffer(buffer) == true);
        REQUIRE(second.getManifest()->getNumContents() == 1);

        CaContent* entry = second.getManifest()->getContent(0);
        REQUIRE(entry->getLocation() == "./model/BorisEJB.xml");
        REQUIRE(entry->isFormat("sbml"));
        REQUIRE(entry->getMaster() == true);
        REQUIRE(second.extractEntryToString("./model/BorisEJB.xml") ==
                archive.extractEntryToString("./model/BorisEJB.xml"));
      }
    }
  }

  GIVEN("an archive initialized from a buffer")
  {
    std::ifstream file(getTestFile("test-data/Smith_2004.omex").c_str(), std::ios::binary);
    std::vector<unsigned char> original((std::istreambuf_iterator<char>(file)),
                                        std::istreambuf_iterator<char>());
    CombineArchive archive;
    REQUIRE(archive.initializeFromBuffer(original, true) == true);

    WHEN("it is written to a buffer")
    {
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("it can be loaded from that buffer and its entries are unchanged")
      {
        CombineArchive second;
        REQUIRE(second.initializeFromBuffer(buffer, true) == true);
        REQUIRE(second.getManifest()->getNamespaces()->hasURI("https://identifiers.org/combine.specifications/omex-manifest"));
        REQUIRE(second.getNumEntries() == archive.getNumEntries());

        for (int i = 0; i < archive.getNumEntries(); ++i)
        {
          std::string location = archive.getEntry(i)->getLocation();
          REQUIRE(second.getEntry(i)->getLocation() == location);
          REQUIRE(second.getEntry(i)->getFormat() == archive.getEntry(i)->getFormat());
          REQUIRE(second.getEntry(i)->getMaster() == archive.getEntry(i)->getMaster());
          if (location != "./manifest.xml")
            REQUIRE(!second.extractEntryToBuffer(location).empty());
          REQUIRE(second.extractEntryToBuffer(location) == archive.extractEntryToBuffer(location));
        }
      }
    }
  }

  GIVEN("an archive with zero sized entries initialized from a file")
  {
    CombineArchive archive;
    REQUIRE(archive.initializeFromArchive(getTestFile("test-data/issue_59.omex")) == true);

    WHEN("it is written to a buffer")
    {
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("it can be loaded from that buffer and its zero sized entry is still present")
      {
        CombineArchive second;
        REQUIRE(second.initializeFromBuffer(buffer) == true);
        REQUIRE(second.getEntryByLocation("sim.sedml") != NULL);
        REQUIRE(second.extractEntryToBuffer("sim.sedml").empty());
      }
    }
  }
}

TEST_CASE("a manifest is always written in the omex namespace", "[combine]")
{
  CaOmexManifest* manifest = readOMEXFromString(
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
    "<omexManifest>"
    "<content location=\"model.xml\" format=\"http://identifiers.org/combine.specifications/sbml\"/>"
    "</omexManifest>");

  REQUIRE(manifest != NULL);
  REQUIRE(manifest->getNumContents() == 1);

  std::string xml = writeOMEXToStdString(manifest);
  REQUIRE(xml.find("<omexManifest xmlns=\"http://identifiers.org/combine.specifications/omex-manifest\">") != std::string::npos);

  delete manifest;
}

namespace
{

std::vector<unsigned char> createArchive(const std::string& manifest,
                                         const std::vector<std::pair<std::string, std::string> >& files)
{
  std::vector<unsigned char> buffer;

  {
    Zipper zipper(buffer);
    std::istringstream manifestStream(manifest);

    zipper.add(manifestStream, "manifest.xml");

    for (size_t i = 0; i < files.size(); ++i)
    {
      std::istringstream fileStream(files[i].second);

      zipper.add(fileStream, files[i].first);
    }

    zipper.close();
  }

  return buffer;
}

std::vector<std::string> zipEntryNames(std::vector<unsigned char>& buffer)
{
  std::vector<std::string> res;
  Unzipper unzipper(buffer);
  std::vector<ZipEntry> entries = unzipper.entries();

  for (size_t i = 0; i < entries.size(); ++i)
    res.push_back(entries[i].name);

  unzipper.close();

  return res;
}

std::string zipEntryContents(std::vector<unsigned char>& buffer, const std::string& name)
{
  std::vector<unsigned char> contents;
  Unzipper unzipper(buffer);

  unzipper.extractEntryToMemory(name, contents);
  unzipper.close();

  return std::string(contents.begin(), contents.end());
}

}

SCENARIO("writing an archive keeps its entries", "[combine]")
{
  GIVEN("an archive with an entry for itself")
  {
    std::vector<unsigned char> original = createArchive(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<omexManifest xmlns=\"http://identifiers.org/combine.specifications/omex-manifest\">"
      "<content location=\"./file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "<content location=\".\" format=\"http://identifiers.org/combine.specifications/omex\"/>"
      "</omexManifest>",
      std::vector<std::pair<std::string, std::string> >(1, std::make_pair("file.txt", "file")));
    CombineArchive archive;
    REQUIRE(archive.initializeFromBuffer(original, true) == true);

    THEN("that entry is not one of its entries")
    {
      REQUIRE(archive.getNumEntries() == 1);
      REQUIRE(archive.getEntryByLocation(".") == NULL);
    }

    WHEN("it is written to a buffer")
    {
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("its manifest still has that entry, at the same position")
      {
        std::string manifest = zipEntryContents(buffer, "manifest.xml");
        size_t fileIndex = manifest.find("location=\"./file.txt\"");
        size_t archiveIndex = manifest.find("location=\".\"");

        REQUIRE(fileIndex != std::string::npos);
        REQUIRE(archiveIndex != std::string::npos);
        REQUIRE(fileIndex < archiveIndex);
        REQUIRE(archive.getNumEntries() == 1);
      }
    }
  }

  GIVEN("a new archive")
  {
    CombineArchive archive;
    archive.addFile(getTestFile("test-data/BorisEJB.xml"),
                    "./model/BorisEJB.xml",
                    "http://identifiers.org/combine.specifications/sbml");

    WHEN("it is written to a buffer")
    {
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("its manifest has no entry for the archive itself")
      {
        REQUIRE(zipEntryContents(buffer, "manifest.xml").find("location=\".\"") == std::string::npos);
      }
    }
  }

  GIVEN("an archive with percent-encoded locations")
  {
    std::vector<std::pair<std::string, std::string> > files;
    files.push_back(std::make_pair("my file.txt", "decoded"));
    files.push_back(std::make_pair("my%20file.txt", "not decoded"));
    files.push_back(std::make_pair("other%20file.txt", "other"));

    std::vector<unsigned char> original = createArchive(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<omexManifest xmlns=\"http://identifiers.org/combine.specifications/omex-manifest\">"
      "<content location=\"./my%20file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "<content location=\"./my%2520file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "<content location=\"./other%20file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "</omexManifest>",
      files);
    CombineArchive archive;
    REQUIRE(archive.initializeFromBuffer(original, true) == true);

    THEN("a location refers to the entry named after its decoded version, if any")
    {
      REQUIRE(archive.extractEntryToString("./my%20file.txt") == "decoded");
      REQUIRE(archive.extractEntryToString("./my%2520file.txt") == "not decoded");
      REQUIRE(archive.extractEntryToString("./other%20file.txt") == "other");
    }

    WHEN("it is written to a buffer")
    {
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("its entries keep their name and contents")
      {
        std::vector<std::string> names = zipEntryNames(buffer);

        REQUIRE(names.size() == 4);
        REQUIRE(names[0] == "my file.txt");
        REQUIRE(names[1] == "my%20file.txt");
        REQUIRE(names[2] == "other%20file.txt");
        REQUIRE(names[3] == "manifest.xml");
        REQUIRE(zipEntryContents(buffer, "my file.txt") == "decoded");
        REQUIRE(zipEntryContents(buffer, "my%20file.txt") == "not decoded");
        REQUIRE(zipEntryContents(buffer, "other%20file.txt") == "other");
      }
    }
  }

  GIVEN("an archive with different locations for the same entry")
  {
    std::vector<unsigned char> original = createArchive(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<omexManifest xmlns=\"http://identifiers.org/combine.specifications/omex-manifest\">"
      "<content location=\"./file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "<content location=\"file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "<content location=\"./my%20file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "<content location=\"./my file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "</omexManifest>",
      std::vector<std::pair<std::string, std::string> >(
        1, std::make_pair("file.txt", "file")));
    std::vector<unsigned char> withMyFile;
    {
      std::vector<std::pair<std::string, std::string> > files;
      files.push_back(std::make_pair("file.txt", "file"));
      files.push_back(std::make_pair("my file.txt", "my file"));
      withMyFile = createArchive(zipEntryContents(original, "manifest.xml"), files);
    }
    CombineArchive archive;
    REQUIRE(archive.initializeFromBuffer(withMyFile, true) == true);

    WHEN("it is written to a buffer")
    {
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("each entry is written once and the manifest keeps all the locations")
      {
        std::vector<std::string> names = zipEntryNames(buffer);

        REQUIRE(names.size() == 3);
        REQUIRE(names[0] == "file.txt");
        REQUIRE(names[1] == "my file.txt");
        REQUIRE(names[2] == "manifest.xml");
        REQUIRE(zipEntryContents(buffer, "file.txt") == "file");
        REQUIRE(zipEntryContents(buffer, "my file.txt") == "my file");

        CombineArchive second;
        REQUIRE(second.initializeFromBuffer(buffer, true) == true);
        REQUIRE(second.getNumEntries() == 4);
      }
    }
  }
}

namespace
{

class TestCombineArchive : public CombineArchive
{
public:
  size_t getNumTempFiles() const
  {
    return mTempFiles.size();
  }
};

std::vector<unsigned char> toBuffer(const std::string& contents)
{
  return std::vector<unsigned char>(contents.begin(), contents.end());
}

std::string toString(const std::vector<unsigned char>& buffer)
{
  return std::string(buffer.begin(), buffer.end());
}

}

SCENARIO("adding a file from a buffer", "[combine]")
{
  GIVEN("a new archive to which a file is added from a buffer")
  {
    TestCombineArchive archive;
    REQUIRE(archive.addFileFromBuffer(toBuffer("buffer"), "./file.txt",
                                      "http://purl.org/NET/mediatypes/text/plain") == true);

    THEN("the buffer is kept in memory and is the contents of the file")
    {
      REQUIRE(archive.getNumTempFiles() == 0);
      REQUIRE(archive.getNumEntries() == 1);
      REQUIRE(toString(archive.extractEntryToBuffer("./file.txt")) == "buffer");
      REQUIRE(toString(archive.extractEntryToBuffer("file.txt")) == "buffer");
      REQUIRE(archive.extractEntryToString("./file.txt") == "buffer");
    }

    WHEN("it is written to a buffer")
    {
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("the file is written with its contents")
      {
        std::vector<std::string> names = zipEntryNames(buffer);

        REQUIRE(names.size() == 2);
        REQUIRE(names[0] == "file.txt");
        REQUIRE(zipEntryContents(buffer, "file.txt") == "buffer");
      }
    }
  }
}

SCENARIO("setting the contents of an entry", "[combine]")
{
  GIVEN("an archive with percent-encoded and different locations for the same entry")
  {
    std::vector<std::pair<std::string, std::string> > files;
    files.push_back(std::make_pair("file.txt", "file"));
    files.push_back(std::make_pair("my file.txt", "my file"));
    files.push_back(std::make_pair("other.txt", "other"));

    std::vector<unsigned char> original = createArchive(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<omexManifest xmlns=\"http://identifiers.org/combine.specifications/omex-manifest\">"
      "<content location=\".\" format=\"http://identifiers.org/combine.specifications/omex\"/>"
      "<content location=\"./file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "<content location=\"file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "<content location=\"./my%20file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\" master=\"true\"/>"
      "<content location=\"./other.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "</omexManifest>",
      files);
    TestCombineArchive archive;
    REQUIRE(archive.initializeFromBuffer(original, true) == true);

    THEN("the contents of an entry that is not in the manifest cannot be set")
    {
      REQUIRE(archive.setEntryContents("./unknown.txt", toBuffer("unknown")) == false);
      REQUIRE(archive.setEntryContents(".", toBuffer("archive")) == false);
      REQUIRE(archive.getNumEntries() == 4);
    }

    WHEN("the contents of some entries are set")
    {
      REQUIRE(archive.setEntryContents("file.txt", toBuffer("new file")) == true);
      REQUIRE(archive.setEntryContents("./my%20file.txt", toBuffer("new my file")) == true);

      THEN("the entries have their new contents, which are kept in memory, and the manifest is unchanged")
      {
        REQUIRE(archive.getNumTempFiles() == 0);
        REQUIRE(archive.getNumEntries() == 4);
        REQUIRE(toString(archive.extractEntryToBuffer("./file.txt")) == "new file");
        REQUIRE(toString(archive.extractEntryToBuffer("file.txt")) == "new file");
        REQUIRE(toString(archive.extractEntryToBuffer("./my%20file.txt")) == "new my file");
        REQUIRE(toString(archive.extractEntryToBuffer("./other.txt")) == "other");
        REQUIRE(archive.extractEntryToString("./my%20file.txt") == "new my file");
        REQUIRE(archive.getMasterFile()->getLocation() == "./my%20file.txt");
      }

      AND_WHEN("it is written to a buffer")
      {
        std::vector<unsigned char> buffer;
        REQUIRE(archive.writeToBuffer(buffer) == true);

        THEN("the entries keep their name and have their new contents")
        {
          std::vector<std::string> names = zipEntryNames(buffer);

          REQUIRE(names.size() == 4);
          REQUIRE(names[0] == "file.txt");
          REQUIRE(names[1] == "my file.txt");
          REQUIRE(names[2] == "other.txt");
          REQUIRE(names[3] == "manifest.xml");
          REQUIRE(zipEntryContents(buffer, "file.txt") == "new file");
          REQUIRE(zipEntryContents(buffer, "my file.txt") == "new my file");
          REQUIRE(zipEntryContents(buffer, "other.txt") == "other");

          CombineArchive second;
          REQUIRE(second.initializeFromBuffer(buffer, true) == true);
          REQUIRE(second.getNumEntries() == 4);
          REQUIRE(second.getMasterFile()->getLocation() == "./my%20file.txt");
          REQUIRE(zipEntryContents(buffer, "manifest.xml").find("location=\".\"") != std::string::npos);
        }
      }
    }
  }

  GIVEN("a new archive with a file on the disc")
  {
    TestCombineArchive archive;
    archive.addFile(getTestFile("test-data/BorisEJB.xml"),
                    "./model/BorisEJB.xml",
                    "http://identifiers.org/combine.specifications/sbml");

    WHEN("the contents of the file are set")
    {
      REQUIRE(archive.setEntryContents("model/BorisEJB.xml", toBuffer("new model")) == true);

      THEN("the file has its new contents and the original file is untouched")
      {
        REQUIRE(archive.getNumEntries() == 1);
        REQUIRE(toString(archive.extractEntryToBuffer("./model/BorisEJB.xml")) == "new model");

        std::ifstream original(getTestFile("test-data/BorisEJB.xml").c_str());
        std::string originalContents((std::istreambuf_iterator<char>(original)),
                                     std::istreambuf_iterator<char>());
        REQUIRE(originalContents != "new model");

        std::vector<unsigned char> buffer;
        REQUIRE(archive.writeToBuffer(buffer) == true);
        REQUIRE(zipEntryContents(buffer, "model/BorisEJB.xml") == "new model");
      }
    }
  }
}

SCENARIO("naming the entries of an archive", "[combine]")
{
  GIVEN("a new archive to which a file with a percent-encoded location is added")
  {
    CombineArchive archive;
    REQUIRE(archive.addFileFromBuffer(toBuffer("my model"), "./my%20model.sedml",
                                      KnownFormats::lookupFormat("sedml"), true) == true);

    WHEN("it is written to a buffer")
    {
      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("the entry of the file is named after its decoded location, which the manifest keeps")
      {
        std::vector<std::string> names = zipEntryNames(buffer);

        REQUIRE(names.size() == 2);
        REQUIRE(names[0] == "my model.sedml");
        REQUIRE(zipEntryContents(buffer, "my model.sedml") == "my model");

        CombineArchive second;
        REQUIRE(second.initializeFromBuffer(buffer, true) == true);
        REQUIRE(second.getNumEntries() == 1);
        REQUIRE(second.getEntry(0)->getLocation() == "./my%20model.sedml");
        REQUIRE(second.getEntry(0)->getMaster() == true);
        REQUIRE(toString(second.extractEntryToBuffer("./my%20model.sedml")) == "my model");
      }
    }
  }

  GIVEN("an archive with an entry named after a percent-encoded location")
  {
    std::vector<std::pair<std::string, std::string> > files;
    files.push_back(std::make_pair("my%20file.txt", "my file"));

    std::vector<unsigned char> original = createArchive(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
      "<omexManifest xmlns=\"http://identifiers.org/combine.specifications/omex-manifest\">"
      "<content location=\"./my%2520file.txt\" format=\"http://purl.org/NET/mediatypes/text/plain\"/>"
      "</omexManifest>",
      files);
    CombineArchive archive;
    REQUIRE(archive.initializeFromBuffer(original, true) == true);

    WHEN("its contents are set, a file with a percent-encoded location is added, and it is written to a buffer")
    {
      REQUIRE(archive.setEntryContents("./my%2520file.txt", toBuffer("new my file")) == true);
      REQUIRE(archive.addFileFromBuffer(toBuffer("new file"), "./new%20file.txt",
                                        "http://purl.org/NET/mediatypes/text/plain") == true);

      std::vector<unsigned char> buffer;
      REQUIRE(archive.writeToBuffer(buffer) == true);

      THEN("the existing entry keeps its name while the new one is named after its decoded location")
      {
        std::vector<std::string> names = zipEntryNames(buffer);

        REQUIRE(names.size() == 3);
        REQUIRE(names[0] == "my%20file.txt");
        REQUIRE(names[1] == "new file.txt");
        REQUIRE(zipEntryContents(buffer, "my%20file.txt") == "new my file");
        REQUIRE(zipEntryContents(buffer, "new file.txt") == "new file");
      }
    }
  }
}
