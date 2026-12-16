#include <combine/combinearchive.h>
#include <combine/knownformats.h>
#include <combine/util.h>

#include <omex/CaOmexManifest.h>
#include <omex/CaContent.h>
#include <omex/CaReader.h>
#include <omex/CaWriter.h>

#include <zipper/zipper.h>
#include <zipper/tools.h>
#include <zipper/unzipper.h>

#include <fstream>
#include <iterator>
#include <sstream>
#include <cstdio>
#include <set>

using namespace zipper;
LIBCOMBINE_CPP_NAMESPACE_USE

namespace
{

int hexValue(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// percent-decodes the given location (e.g., "my%20file.txt" becomes
// "my file.txt"), leaving any invalid percent-encoding as is
std::string percentDecode(const std::string &location)
{
  std::string res;
  res.reserve(location.size());

  for (size_t i = 0; i < location.size(); ++i)
  {
    if (location[i] == '%' && i + 2 < location.size())
    {
      int high = hexValue(location[i + 1]);
      int low = hexValue(location[i + 2]);

      if (high >= 0 && low >= 0)
      {
        res += static_cast<char>(high * 16 + low);
        i += 2;
        continue;
      }
    }

    res += location[i];
  }

  return res;
}

}

CombineArchive::CombineArchive()
  : mpManifest(NULL)
  , mMap()
  , mMetadataMap()
  , mpUnzipper(NULL)
  , mpArchiveEntry(NULL)
  , mArchiveEntryIndex(0)
  , mTempFiles()
{
}

CombineArchive::~CombineArchive()
{
  cleanUp();
  // TODO: delete files if we extracted things somewhere
}

bool
CombineArchive::extractTo(const std::string &directory)
{
  if (mpUnzipper != NULL)
  {
    return mpUnzipper->extract(directory);
  }

  return true;
}

bool
CombineArchive::initializeFromDirectory(const std::string &directory)
{
  return true;
}

bool 
CombineArchive::initializeFromUnzipper(
  zipper::Unzipper* pUnzipper,
  bool skipOmex/*=false*/)
{
  if (mpUnzipper != NULL && mpUnzipper != pUnzipper)
    delete mpUnzipper;
    
  mpUnzipper = pUnzipper;

  // now build the map of all files in the archive
  std::vector<zipper::ZipEntry> entries = mpUnzipper->entries();
  for (std::vector<zipper::ZipEntry>::iterator it = entries.begin(); 
       it != entries.end(); ++it)
  {
    mMap[(*it).name] = "unzipper://" + (*it).name;
    mZipEntryNames.insert((*it).name);
  }

  if (mMap.find("manifest.xml") == mMap.end())
  {
    // invalid COMBINE archive, it should always have a manifest
    cleanUp();
    return false;
  }

  // read manifest
  std::ostringstream manifest;
  mpUnzipper->extractEntryToStream("manifest.xml", manifest);
  mpManifest = readOMEXFromString(manifest.str().c_str());

  if (mpManifest == NULL)
  {
    // invalid COMBINE archive, it should always have a valid manifest
    cleanUp();
    return false;
  }

  // remove the actual manifest entry from the manifest
  for (unsigned int i = 0; i < mpManifest->getNumContents(); ++i)
  {
    CaContent* current = mpManifest->getContent(i);
    if (current->getLocation() != ".")
      continue;

    // keep track of the entry, so that it can be added back when writing
    mpArchiveEntry = mpManifest->removeContent(i);
    mArchiveEntryIndex = i;
    break;
  }
  mMap.erase("manifest.xml");

  // if metadata processing is not requested, skip it
  if (skipOmex) return true;

  // now go through the list again and extract all metadata
  // elements from the content list, leaving only those that
  // do not conform to the OmexMetadata
  unsigned int numContents = mpManifest->getNumContents();
  for (unsigned int i = numContents; i >= 1; --i)
  {
    CaContent* current = mpManifest->getContent(i-1);
    if ( current == NULL || !current->isFormat("omex"))
      continue;

    std::vector<OmexDescription> descriptions =
        OmexDescription::parseString(extractEntryToString(current->getLocation()));

    if (descriptions.empty())
      continue;

    bool added = false;
    std::vector<OmexDescription>::iterator it = descriptions.begin();
    for (; it != descriptions.end(); ++it)
    {
      if (!it->isEmpty())
      {
        mMetadataMap[it->getAbout()]  = *it;
        added = true;
      }
    }

    if (added)
    {
      delete mpManifest->removeContent(i-1);
    }

  }

  return true;
}


bool
CombineArchive::initializeFromArchive(
    const std::string &archiveFile,
    bool skipOmex /*= false*/)
{  
  cleanUp();

  try 
  {
    mpUnzipper = new Unzipper(archiveFile);
  }
  catch (const std::exception&)
  {
    // something went wrong
    cleanUp();
    return false;
  }

  return initializeFromUnzipper(mpUnzipper, skipOmex);
}

bool
CombineArchive::initializeFromBuffer(
    const std::vector<unsigned char>& pBuffer,
    bool skipOmex /*= false*/)
{
  cleanUp();

  try
  {
    auto buffer = const_cast<std::vector<unsigned char> &>(pBuffer);

    mpUnzipper = new Unzipper(buffer);
  }
  catch (const std::exception&)
  {
    // something went wrong
    cleanUp();
    return false;
  }

  return initializeFromUnzipper(mpUnzipper, skipOmex);
}

bool CombineArchive::cleanUp()
{
  mMap.clear();
  mMetadataMap.clear();
  mBuffers.clear();
  mZipEntryNames.clear();

  if (mpUnzipper != NULL)
  {
    delete mpUnzipper;
    mpUnzipper = NULL;
  }

  if (mpManifest != NULL)
  {
    delete mpManifest;
    mpManifest = NULL;
  }

  if (mpArchiveEntry != NULL)
  {
    delete mpArchiveEntry;
    mpArchiveEntry = NULL;
  }

  mArchiveEntryIndex = 0;

  for(std::vector<std::string>::iterator it = mTempFiles.begin(); 
      it != mTempFiles.end(); ++it)
  {
    std::remove((*it).c_str());
  }

  mTempFiles.clear();

  return true;
}

std::string CombineArchive::getNextFilename(const std::string& prefix,
                                            const std::string& suffix)
{
  std::string fileName = prefix + suffix;
  int count = 0;
  while (getEntryByLocation(fileName) != NULL)
  {
    std::stringstream nameStream;
    nameStream << prefix << "_" << ++count << suffix;
    fileName = nameStream.str();
  }

  return fileName;
}

int
CombineArchive::addMetadataToArchive(OmexDescription& desc, Zipper *zipper)
{
  if (desc.isEmpty() || zipper == NULL || mpManifest == NULL)
    return LIBCOMBINE_OPERATION_FAILED;

  std::string fileName = getNextFilename("metadata", ".rdf");
  std::stringstream content; content << desc.toXML();
  zipper->add(content, fileName);

  CaContent* entry = mpManifest->createContent();
  entry->setLocation(fileName);
  entry->setFormat(KnownFormats::lookupFormat("omex"));
  entry->setMaster(false);
  
  return LIBCOMBINE_OPERATION_SUCCESS;
}

bool CombineArchive::writeToZipper(Zipper &zipper)
{
  unsigned int numContents = mpManifest->getNumContents();
  bool hasArchiveEntry = false;
  std::set<std::string> zipEntryNames;

  // add all files
  for(unsigned int i = 0; i < numContents; ++i)
  {
    const CaContent* entry = mpManifest->getContent(i);
    std::string targetName = entry->getLocation();
    if (targetName == ".")
    {
      // skip manifest for now (will be generated below)
      hasArchiveEntry = true;
      continue;
    }

    std::map<std::string, std::string>::iterator it = mapIterator(targetName);
    std::string sourceFile = it != mMap.end() ? it->second : std::string();

    if (targetName.find("./") == 0)
      targetName = targetName.substr(2);

    if (targetName.find("/") == 0)
      targetName = targetName.substr(1);

    if (targetName == "manifest.xml")
    {
      // skip any entry for the manifest itself (it is generated below and
      // would otherwise be added twice)
      continue;
    }

    // a file that comes from the archive this instance was initialized from
    // keeps the name of its entry in that archive (e.g., "my file.txt" for a
    // "my%20file.txt" location), even if its contents were set since then
    // (in which case its contents are kept in memory under that name). Any
    // other file is named after its percent-decoded location since a location
    // is a URI reference while the name of an entry is a file name (e.g., "my
    // file.txt" for a "my%20file.txt" location). An entry with no source (e.g.,
    // a "%2E/" location) keeps its name as is, since decoding it could make it
    // look like it refers to the archive itself (e.g., "./")
    std::string zipEntryName = targetName;

    if (sourceFile.find("unzipper://") == 0)
    {
      zipEntryName = sourceFile.substr(std::string("unzipper://").length());
    }
    else
    {
      if (sourceFile.find("memory://") == 0)
      {
        zipEntryName = sourceFile.substr(std::string("memory://").length());

        if (zipEntryName.find("./") == 0)
          zipEntryName = zipEntryName.substr(2);

        if (zipEntryName.find("/") == 0)
          zipEntryName = zipEntryName.substr(1);
      }

      if (!sourceFile.empty()
          && mZipEntryNames.find(zipEntryName) == mZipEntryNames.end())
        zipEntryName = percentDecode(zipEntryName);
    }

    if (!zipEntryNames.insert(zipEntryName).second)
    {
      // skip a file that has already been added (e.g., because different
      // locations, like "./file.txt" and "file.txt", refer to it)
      continue;
    }

    if (sourceFile.find("unzipper://") == 0 || sourceFile.find("memory://") == 0)
    {
      // read the file from memory rather than from the disc
      std::vector<unsigned char> contents;

      getContents(it, contents);

      std::istringstream in(std::string(contents.begin(), contents.end()),
                            std::ios::binary);
      zipper.add(in, zipEntryName);
    }
    else
    {
      std::ifstream in(sourceFile.c_str(), std::ios::binary);
      zipper.add(in, zipEntryName);
      in.close();
    }
  }

  // add metadata elements

  // add the main metadata information first if existing.
  std::map<std::string, OmexDescription>::iterator it = mMetadataMap.begin();
  for (; it != mMetadataMap.end(); ++it)
  {
    if (!hasMetadataForLocation(it->first))
      continue;

    // temporary add metadata entries
    addMetadataToArchive(it->second, &zipper);
  }

  // temporarily add back the entry for the archive itself, if it was removed
  // when this archive was initialized and the manifest doesn't have one
  bool addArchiveEntry = mpArchiveEntry != NULL && !hasArchiveEntry;
  unsigned int archiveEntryIndex =
    mArchiveEntryIndex < numContents ? mArchiveEntryIndex : numContents;

  if (addArchiveEntry)
    mpManifest->getListOfContents()->insert((int) archiveEntryIndex,
                                            mpArchiveEntry);

  // add manifest
  std::stringstream str; str << writeOMEXToStdString(mpManifest);
  zipper.add(str, "manifest.xml");

  // remove additional entries added 
  if (addArchiveEntry)
    delete mpManifest->removeContent(archiveEntryIndex);

  while (numContents != mpManifest->getNumContents())
    delete mpManifest->removeContent(numContents);

  zipper.close();
  return true;
}

bool CombineArchive::writeToFile(const std::string &fileName)
{
  if (mpManifest == NULL)
    return false;

  // if the file already exists remove it
  if (zipper::checkFileExists(fileName))
  {
    std::remove(fileName.c_str());
  }

  Zipper zipper(fileName);
  zipper.open();

  return writeToZipper(zipper);
}

bool CombineArchive::writeToBuffer(std::vector<unsigned char> &buffer)
{
  buffer.clear();

  if (mpManifest == NULL)
    return false;

  try
  {
    // the buffer gets filled when the zipper is closed
    Zipper zipper(buffer);

    return writeToZipper(zipper);
  }
  catch (const std::exception&)
  {
    // something went wrong
  }

  buffer.clear();
  return false;
}

std::map<std::string, std::string>::iterator
CombineArchive::mapIterator(const std::string &name)
{
  std::vector<std::string> names(1, name);

  if (name.find("./") == 0)
    names.push_back(name.substr(2));
  else if (name.find("/") == 0)
    names.push_back(name.substr(1));
  else
    names.push_back("./" + name);

  for (std::vector<std::string>::iterator nameIt = names.begin();
       nameIt != names.end(); ++nameIt)
  {
    std::string decodedName = percentDecode(*nameIt);
    std::map<std::string, std::string>::iterator it;

    if (decodedName != *nameIt)
    {
      it = mMap.find(decodedName);
      if (it != mMap.end())
        return it;
    }

    it = mMap.find(*nameIt);
    if (it != mMap.end())
      return it;
  }

  return mMap.end();
}

bool
CombineArchive::getContents(std::map<std::string, std::string>::iterator it,
                            std::vector<unsigned char>& contents)
{
  contents.clear();

  if (it == mMap.end())
    return false;

  const std::string& filename = it->second;

  if (filename.find("memory://") == 0)
  {
    std::map<std::string, std::vector<unsigned char> >::const_iterator buffer =
      mBuffers.find(filename.substr(std::string("memory://").length()));

    if (buffer == mBuffers.end())
      return false;

    contents = buffer->second;
    return true;
  }

  if (filename.find("unzipper://") == 0)
  {
    if (mpUnzipper == NULL)
      return false;

    return mpUnzipper->extractEntryToMemory(
      filename.substr(std::string("unzipper://").length()), contents);
  }

  std::ifstream in(filename.c_str(), std::ios::binary);
  if (!in.good())
    return false;

  contents.assign(std::istreambuf_iterator<char>(in),
                  std::istreambuf_iterator<char>());
  return true;
}

bool
CombineArchive::getStream(const std::string &name,
                          std::ifstream &stream)
{
  auto it = mapIterator(name);
  if (it == mMap.end())
    return false;

  std::string filename = (*it).second;
  if (filename.find("unzipper://") == 0)
  {
    filename = filename.substr(std::string("unzipper://").length());
    if (mpUnzipper == NULL) return false;
    std::string tempFile = Util::getTempFilename();
    std::ofstream tempStream(tempFile.c_str(), std::ios::out | std::ios::binary);
    bool result = mpUnzipper->extractEntryToStream(filename, tempStream);
    tempStream.close();
    if (!result)
    {
      std::remove(tempFile.c_str());
      return false;
    }

    mTempFiles.push_back(tempFile);
    filename = tempFile;
  }
  else if (filename.find("memory://") == 0)
  {
    std::vector<unsigned char> contents;
    getContents(it, contents);
    std::string tempFile = Util::getTempFilename();
    std::ofstream tempStream(tempFile.c_str(), std::ios::out | std::ios::binary);
    tempStream.write(reinterpret_cast<const char*>(contents.data()),
                     static_cast<std::streamsize>(contents.size()));
    tempStream.close();

    mTempFiles.push_back(tempFile);
    filename = tempFile;
  }
  
  stream.open(filename.c_str(), std::ios::binary);
   
  return true;
}

const CaOmexManifest *
CombineArchive::getManifest() const
{
  return mpManifest;
}

CaOmexManifest *
CombineArchive::getManifest()
{
  return mpManifest;
}

const CaContent *
CombineArchive::getMasterFile() const
{
  if (mpManifest == NULL) return NULL;

  for (unsigned int i = 0;i < mpManifest->getNumContents(); ++i)
  {
    const CaContent* current = mpManifest->getContent(i);
    if (current->isSetMaster() && current->getMaster())
      return current;
  }

  return NULL;
}

const CaContent *
CombineArchive::getMasterFile(const std::string &formatKey) const
{
  if (mpManifest == NULL) return NULL;

  for (unsigned int i = 0;i < mpManifest->getNumContents(); ++i)
  {
    const CaContent* current = mpManifest->getContent(i);
    if (current->isSetMaster() && current->getMaster() &&
        KnownFormats::isFormat(formatKey, current->getFormat()))
      return current;
  }

  return NULL;
}

const CaContent *
CombineArchive::getEntryByFormat(const std::string &formatKey) const
{
  if (mpManifest == NULL) return NULL;

  for (unsigned int i = 0;i < mpManifest->getNumContents(); ++i)
  {
    const CaContent* current = mpManifest->getContent(i);
    if (KnownFormats::isFormat(formatKey, current->getFormat()))
      return current;
  }

  return NULL;
}

const CaContent *
CombineArchive::getEntryByLocation(const std::string &location) const
{
  if (mpManifest == NULL) return NULL;

  for (unsigned int i = 0;i < mpManifest->getNumContents(); ++i)
  {
    const CaContent* current = mpManifest->getContent(i);
    if (current->getLocation() == location ||
        current->getLocation() == "./" + location ||
        (location.find("./") == 0 && current->getLocation() == location.substr(2)) ||
        (location.find("/") == 0 && current->getLocation() == location.substr(1)) )
      return current;
  }

  return NULL;
}

std::vector<std::string>
CombineArchive::getAllLocations() const
{
  std::vector<std::string> result;

  if (mpManifest == NULL)
    return result;

  for (unsigned int i = 0; i < mpManifest->getNumContents(); ++i)
    result.push_back(mpManifest->getContent(i)->getLocation());

  return result;
}

int 
CombineArchive::getNumEntries() const
{
  if (mpManifest == NULL) return 0;
  return mpManifest->getNumContents();
}

const CaContent * 
CombineArchive::getEntry(int index) const
{
  if (mpManifest == NULL) return NULL;
  return mpManifest->getContent(index);
}

OmexDescription
CombineArchive::getMetadataForLocation(const std::string &location) const
{
  std::map<std::string, OmexDescription>::const_iterator it = mMetadataMap.find(location);
  if (it != mMetadataMap.end())
    return it->second;

  return OmexDescription();
}

bool 
CombineArchive::hasMetadataForLocation(const std::string& location) const
{
  std::map<std::string, OmexDescription>::const_iterator it = mMetadataMap.find(location);
  return it != mMetadataMap.end();
}

void
CombineArchive::setManifest(CaOmexManifest *value)
{
  cleanUp();

  mpManifest = value;
}

bool
CombineArchive::addFile(const std::string &fileName,
                        const std::string &targetName,
                        const std::string &format,
                        bool isMaster)
{
  if (mpManifest == NULL)
  {
    mpManifest = new CaOmexManifest();
  }

  CaContent* content = mpManifest->createContent();
  content->setLocation(targetName);
  content->setFormat(format);
  content->setMaster(isMaster);

  mMap[targetName] = fileName;

  return true;
}

bool 
CombineArchive::addFileFromString(const std::string& content,
                                  const std::string& targetName,
                                  const std::string& format,
                                  bool isMaster)
{
   std::stringstream str; str << content;
   return addFile(str, targetName, format, isMaster);
}

bool
CombineArchive::addFile(std::istream &stream,
                        const std::string &targetName,
                        const std::string &format,
                        bool isMaster)
{
  std::string tempFilename = Util::getTempFilename();
  mTempFiles.push_back(tempFilename);

  std::ofstream out(tempFilename.c_str(), std::ios::out | std::ios::binary);
  Util::copyStream(stream, out);

  return addFile(tempFilename, targetName, format, isMaster);
}

bool
CombineArchive::addFileFromBuffer(const std::vector<unsigned char> &buffer,
                                  const std::string &targetName,
                                  const std::string &format,
                                  bool isMaster)
{
  // keep the buffer in memory rather than in a temporary file
  mBuffers[targetName] = buffer;

  return addFile("memory://" + targetName, targetName, format, isMaster);
}

bool
CombineArchive::setEntryContents(const std::string &location,
                                 const std::vector<unsigned char> &buffer)
{
  if (location == "." || getEntryByLocation(location) == NULL)
    return false;

  // keep the new contents in memory under the name of the file that the
  // location refers to, if any, so that the name of its entry is kept when
  // writing this archive (and so that any other location that refers to the
  // same file also gets the new contents)
  std::map<std::string, std::string>::iterator it = mapIterator(location);
  std::string name = it != mMap.end() ? it->first : location;

  mBuffers[name] = buffer;
  mMap[name] = "memory://" + name;

  return true;
}

int
CombineArchive::addMetadata(const std::string &targetName,
                            const OmexDescription &description)
{
  if (description.isEmpty())
    return LIBCOMBINE_OPERATION_FAILED;

  mMetadataMap[targetName] = description;
  
  return LIBCOMBINE_OPERATION_SUCCESS;
}

bool
CombineArchive::extractEntry(const std::string &name,
                             const std::string &destination)
{
  std::string target(destination);
  if (target.empty())
    target = "./" + name;
  if (isDirectory(target))
    target += "/" + name;

  std::ofstream stream(target.c_str(), std::ios::out | std::ios::binary);
  bool result = extractEntryToStream(name, stream);
  stream.close();
  return result;
}

bool
CombineArchive::extractEntryToStream(const std::string& name,
                                     std::ostream& stream)
{
  std::ifstream in;
  if (!getStream(name, in))
    return false;

  Util::copyStream(in, stream);
  in.close();

  return true;
}

std::string
CombineArchive::extractEntryToString(const std::string& name)
{
  std::ostringstream stream;
  extractEntryToStream(name, stream);
  return stream.str();
}

std::vector<unsigned char>
CombineArchive::extractEntryToBuffer(const std::string& name)
{
  std::vector<unsigned char> res;
  getContents(mapIterator(name), res);

  return res;
}
