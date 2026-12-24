/* Copyright (c) 2015-2025. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include <simgrid/plugins/file_system.h>
#include <simgrid/s4u/Comm.hpp>
#include <simgrid/s4u/Disk.hpp>
#include <simgrid/s4u/Engine.hpp>
#include <simgrid/s4u/Host.hpp>
#include <simgrid/s4u/VirtualMachine.hpp>
#include <simgrid/simcall.hpp>
#include <xbt/asserts.h>
#include <xbt/config.hpp>
#include <xbt/file.hpp>
#include <xbt/log.h>
#include <xbt/parse_units.hpp>

#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/split.hpp>
#include <fstream>
#include <numeric>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(s4u_file, s4u, "S4U files");

/** @defgroup plugin_filesystem Plugin FileSystem
 *
 * This adds the notion of Files on top of the storage notion that provided by the core of SimGrid.
 * Activate this plugin at will.
 */

namespace simgrid {

template class xbt::Extendable<s4u::File>;

namespace s4u {
simgrid::xbt::Extension<Disk, FileSystemDiskExt> FileSystemDiskExt::EXTENSION_ID;
simgrid::xbt::Extension<Host, FileDescriptorHostExt> FileDescriptorHostExt::EXTENSION_ID;
int FileDescriptorHostExt::max_file_descriptors;

const Disk* File::find_local_disk_on(const Host* host)
{
  const Disk* local_disk = nullptr;
  for (auto const& disk : host->get_disks()) {
    std::string current_mount;
    if (disk->get_host() != host)
      current_mount = disk->extension<FileSystemDiskExt>()->get_mount_point(disk->get_host());
    else
      current_mount = disk->extension<FileSystemDiskExt>()->get_mount_point();

    if (fullpath_.rfind(current_mount, 0) == 0 && current_mount.length() > mount_point_.length()) {
      /* The current mount name is found in the full path and is bigger than the previous*/
      local_disk = disk;

      /* Mount point found, split fullpath_ into mount_name and path+filename*/
      mount_point_ = std::move(current_mount);
      if (mount_point_ == "/")
        path_ = fullpath_;
      else
        path_ = fullpath_.substr(mount_point_.length(), fullpath_.length());
      XBT_DEBUG("%s + %s", mount_point_.c_str(), path_.c_str());
    }
  }
  xbt_assert(local_disk != nullptr, "Can't find mount point for '%s' on '%s'", fullpath_.c_str(), host->get_cname());
  return local_disk;
}

File::File(const std::string& fullpath, void* userdata) : File(fullpath, Host::current(), userdata) {}

File::File(const std::string& fullpath, const_sg_host_t host, void* userdata) : fullpath_(fullpath)
{
  kernel::actor::simcall_answered([this, &host, userdata] {
    this->set_data(userdata);
    // this cannot fail because we get a xbt_die if the mountpoint does not exist
    local_disk_ = find_local_disk_on(host);

    // assign a file descriptor id to the newly opened File
    auto* ext = host->extension<FileDescriptorHostExt>();
    if (ext->file_descriptor_table == nullptr) {
      ext->file_descriptor_table = std::make_unique<std::vector<int>>(FileDescriptorHostExt::max_file_descriptors);
      std::iota(ext->file_descriptor_table->rbegin(), ext->file_descriptor_table->rend(), 0); // Fill with ..., 1, 0.
    }
    xbt_assert(not ext->file_descriptor_table->empty(), "Too much files are opened! Some have to be closed.");
    desc_id = ext->file_descriptor_table->back();
    ext->file_descriptor_table->pop_back();

    std::map<std::string, sg_size_t, std::less<>>* content = nullptr;
    content = local_disk_->extension<FileSystemDiskExt>()->get_content();

    // if file does not exist create an empty file
    if (content) {
      auto sz = content->find(path_);
      if (sz != content->end()) {
        size_ = sz->second;
	XBT_DEBUG("\tOpen file '%s', size %llu", path_.c_str(), size_);
      } else {
        size_ = 0;
        content->insert({path_, size_});
        XBT_DEBUG("File '%s' was not found, file created.", path_.c_str());
      }
    }
  });
}

File::~File() = default;

File* File::open(const std::string& fullpath, void* userdata)
{
  return new File(fullpath, userdata);
}

File* File::open(const std::string& fullpath, const_sg_host_t host, void* userdata)
{
  return new File(fullpath, host, userdata);
}

void File::close()
{
  auto* host = Host::current();
  if (dynamic_cast<VirtualMachine*>(host)) //For VirtualMachine, have to work with the PM
    host = static_cast<VirtualMachine*>(host)->get_pm();
  std::vector<int>* desc_table = host->extension<FileDescriptorHostExt>()->file_descriptor_table.get();
  kernel::actor::simcall_answered([this, desc_table] { desc_table->push_back(this->desc_id); });
  delete this;
}

void File::dump() const
{
  XBT_INFO("File Descriptor information:\n"
      "\t\tFull path: '%s'\n"
      "\t\tSize: %llu\n"
      "\t\tMount point: '%s'\n"
      "\t\tDisk Id: '%s'\n"
      "\t\tHost Id: '%s'\n"
      "\t\tFile Descriptor Id: %d",
      get_path(), size_, mount_point_.c_str(), local_disk_->get_cname(), local_disk_->get_host()->get_cname(),
      desc_id);
}

sg_size_t File::read(sg_size_t size)
{
  if (size_ == 0) /* Nothing to read, return */
    return 0;
  Host* host          = nullptr;
  // if the current position is close to the end of the file, we may not be able to read the requested size
  sg_size_t to_read   = std::min(size, size_ - current_position_);
  sg_size_t read_size = 0;

  /* Find the host where the file is physically located and read it */
  host = local_disk_->get_host();
  XBT_DEBUG("READ %s on disk '%s'", get_path(), local_disk_->get_cname());
  read_size = local_disk_->read(to_read);

  current_position_ += read_size;

  if (host && host->get_name() != Host::current()->get_name() && read_size > 0) {
    /* the file is hosted on a remote host, initiate a communication between src and dest hosts for data transfer */
    XBT_DEBUG("File is on %s remote host, initiate data transfer of %llu bytes.", host->get_cname(), read_size);
    Comm::sendto(host, Host::current(), read_size);
  }

  return read_size;
}

/** @brief Write into a file (local or remote)
 * @ingroup plugin_filesystem
 *
 * @param size of the file to write
 * @param write_inside
 * @return the number of bytes successfully write or -1 if an error occurred
 */
sg_size_t File::write(sg_size_t size, bool write_inside)
{
  if (size == 0) /* Nothing to write, return */
    return 0;

  sg_size_t write_size = 0;
  /* Find the host where the file is physically located (remote or local)*/
  if (Host* host = local_disk_->get_host(); host && host->get_name() != Host::current()->get_name()) {
    /* the file is hosted on a remote host, initiate a communication between src and dest hosts for data transfer */
    XBT_DEBUG("File is on %s remote host, initiate data transfer of %llu bytes.", host->get_cname(), size);
    Comm::sendto(Host::current(), host, size);
  }
  XBT_DEBUG("WRITE %s on disk '%s'. size '%llu/%llu' '%llu:%llu'", get_path(), local_disk_->get_cname(), size, size_,
            sg_disk_get_size_used(local_disk_), sg_disk_get_size(local_disk_));
  // If the disk is full before even starting to write
  if (sg_disk_get_size_used(local_disk_) >= sg_disk_get_size(local_disk_))
    return 0;
  if (not write_inside)
    /* Subtract the part of the file that might disappear from the used sized on the storage element */
    local_disk_->extension<FileSystemDiskExt>()->decr_used_size(size_ - current_position_);
  write_size = local_disk_->write(size);
  update_position(current_position_ + write_size);

  return write_size;
}

sg_size_t File::size() const
{
  return size_;
}

void File::seek(sg_offset_t offset)
{
  update_position(offset);
}

void File::seek(sg_offset_t offset, int origin)
{
  switch (origin) {
    case SEEK_SET:
      update_position(offset);
     break;
    case SEEK_CUR:
      update_position(current_position_ + offset);
      break;
    case SEEK_END:
      update_position(size_ + offset);
      break;
    default:
      break;
  }
}

void File::update_position(sg_offset_t position)
{
  xbt_assert(position >= 0, "Error in seek, cannot seek before file %s", get_path());
  current_position_ = position;
  if(current_position_>size_){
    XBT_DEBUG("Updating size of file %s from %llu to %lld", path_.c_str(), size_, position);
    local_disk_->extension<FileSystemDiskExt>()->incr_used_size(current_position_-size_);
    size_ = current_position_;

    kernel::actor::simcall_answered([this] {
    std::map<std::string, sg_size_t, std::less<>>* content = local_disk_->extension<FileSystemDiskExt>()->get_content();
    content->erase(path_);
    content->insert({path_, size_});
  });
  }
}

sg_size_t File::tell() const
{
  return current_position_;
}

void File::move(const std::string& fullpath) const
{
  /* Check if the new full path is on the same mount point */
  if (fullpath.rfind(mount_point_, 0) == 0) {
    std::map<std::string, sg_size_t, std::less<>>* content = nullptr;
    content = local_disk_->extension<FileSystemDiskExt>()->get_content();
    if (content) {
      auto sz = content->find(path_);
      if (sz != content->end()) { // src file exists
        sg_size_t new_size = sz->second;
        content->erase(path_);
        std::string path = fullpath.substr(mount_point_.length(), fullpath.length());
        content->insert({path.c_str(), new_size});
        XBT_DEBUG("Move file from %s to %s, size '%llu'", path_.c_str(), fullpath.c_str(), new_size);
      } else {
        XBT_WARN("File %s doesn't exist", path_.c_str());
      }
    }
  } else {
    XBT_WARN("New full path %s is not on the same mount point: %s.", fullpath.c_str(), mount_point_.c_str());
  }
}

int File::unlink() const
{
  /* Check if the file is on local storage */
  auto* content    = local_disk_->extension<FileSystemDiskExt>()->get_content();
  const char* name = local_disk_->get_cname();

  if (not content || not content->contains(path_)) {
    XBT_WARN("File %s is not on disk %s. Impossible to unlink", path_.c_str(), name);
    return -1;
  } else {
    XBT_DEBUG("UNLINK %s of size %llu on disk '%s'", path_.c_str(), size_, name);

    local_disk_->extension<FileSystemDiskExt>()->decr_used_size(size_);
    // Remove the file from storage
    content->erase(path_);

    return 0;
  }
}

int File::remote_copy(sg_host_t host, const std::string& fullpath)
{
  /* Find the host where the file is physically located and read it */
  Host* src_host      = nullptr;
  sg_size_t read_size = 0;

  Host* dst_host = host;
  size_t longest_prefix_length = 0;

  seek(0, SEEK_SET);

  src_host = local_disk_->get_host();
  XBT_DEBUG("READ %s on disk '%s'", get_path(), local_disk_->get_cname());
  read_size = local_disk_->read(size_);
  current_position_ += read_size;

  const Disk* dst_disk = nullptr;

  for (auto const& disk : host->get_disks()) {
    std::string current_mount = disk->extension<FileSystemDiskExt>()->get_mount_point();
    std::string mount_point   = fullpath.substr(0, current_mount.length());
    if (mount_point == current_mount && current_mount.length() > longest_prefix_length) {
      /* The current mount name is found in the full path and is bigger than the previous*/
      longest_prefix_length = current_mount.length();
      dst_disk              = disk;
    }
  }

  if (dst_disk == nullptr) {
    XBT_WARN("Can't find mount point for '%s' on destination host '%s'", fullpath.c_str(), host->get_cname());
    return -1;
  }

  if (src_host) {
    XBT_DEBUG("Initiate data transfer of %llu bytes between %s and %s.", read_size, src_host->get_cname(),
              dst_host->get_cname());
    Comm::sendto(src_host, dst_host, read_size);
  }

  /* Create file on remote host, write it and close it */
  auto* fd = File::open(fullpath, dst_host, nullptr);
  fd->write(read_size);
  fd->close();
  return 0;
}

int File::remote_move(sg_host_t host, const std::string& fullpath)
{
  int res = remote_copy(host, fullpath);
  unlink();
  return res;
}

FileSystemDiskExt::FileSystemDiskExt(const Disk* ptr)
{
  if (const char* size_str = ptr->get_property("size")) {
    std::string dummyfile;
    size_ =
        static_cast<unsigned long long>(xbt_parse_get_size(dummyfile, -1, size_str, "disk size " + ptr->get_name()));
  }

  if (const char* current_mount_str = ptr->get_property("mount"))
    mount_point_ = current_mount_str;
  else
    mount_point_ = "/";

  if (const char* content_str = ptr->get_property("content"))
    content_.reset(parse_content(content_str));
  if (not content_)
    content_.reset(new decltype(content_)::element_type());
}

std::map<std::string, sg_size_t, std::less<>>* FileSystemDiskExt::parse_content(const std::string& filename)
{
  if (filename.empty())
    return nullptr;

  auto* parse_content = new std::map<std::string, sg_size_t, std::less<>>();

  auto fs = std::unique_ptr<std::ifstream>(simgrid::xbt::path_ifsopen(filename));
  xbt_assert(not fs->fail(), "Cannot open file '%s' (path=%s)", filename.c_str(),
             simgrid::xbt::path_to_string().c_str());

  std::string line;
  std::vector<std::string> tokens;
  do {
    std::getline(*fs, line);
    boost::trim(line);
    if (line.length() > 0) {
      boost::split(tokens, line, boost::is_any_of(" \t"), boost::token_compress_on);
      xbt_assert(tokens.size() == 2, "Parse error in %s: %s", filename.c_str(), line.c_str());
      sg_size_t size = std::stoull(tokens.at(1));

      used_size_ += size;
      parse_content->insert({tokens.front(), size});
    }
  } while (not fs->eof());
  return parse_content;
}

void FileSystemDiskExt::add_remote_mount(Host* host, const std::string& mount_point)
{
  remote_mount_points_.try_emplace(host, mount_point);
}

void FileSystemDiskExt::decr_used_size(sg_size_t size)
{
  simgrid::kernel::actor::simcall_answered([this, size] { used_size_ -= size; });
}

void FileSystemDiskExt::incr_used_size(sg_size_t size)
{
  simgrid::kernel::actor::simcall_answered([this, size] { used_size_ += size; });
}
}
}

using simgrid::s4u::FileDescriptorHostExt;
using simgrid::s4u::FileSystemDiskExt;

static void on_disk_creation(simgrid::s4u::Disk& d)
{
  d.extension_set(new FileSystemDiskExt(&d));
}

static void on_host_creation(simgrid::s4u::Host& host)
{
  host.extension_set<FileDescriptorHostExt>(new FileDescriptorHostExt());
}

 static void on_platform_created()
 {
   for (auto const& host : simgrid::s4u::Engine::get_instance()->get_all_hosts()) {
     const char* remote_disk_str = host->get_property("remote_disk");
     if (not remote_disk_str)
       continue;
     std::vector<std::string> tokens;
     boost::split(tokens, remote_disk_str, boost::is_any_of(":"));
     std::string mount_point = tokens[0];
     simgrid::s4u::Host* remote_host = simgrid::s4u::Host::by_name_or_null(tokens[2]);
     xbt_assert(remote_host, "You're trying to access a host that does not exist. Please check your platform file");

     const simgrid::s4u::Disk* disk = nullptr;
     for (auto const& d : remote_host->get_disks())
       if (d->get_name() == tokens[1]) {
         disk = d;
         break;
       }

     xbt_assert(disk, "You're trying to mount a disk that does not exist. Please check your platform file");
     disk->extension<FileSystemDiskExt>()->add_remote_mount(remote_host, mount_point);
   }
}

/* **************************** Public interface *************************** */
/** @brief Initialize the file system plugin.
    @ingroup plugin_filesystem

    @beginrst
    See the examples in :ref:`s4u_ex_disk_io`.
    @endrst
 */
void sg_storage_file_system_init()
{
  FileDescriptorHostExt::max_file_descriptors = 1024;
  simgrid::config::bind_flag(FileDescriptorHostExt::max_file_descriptors, "storage/max_file_descriptors",
                             "Maximum number of concurrently opened files per host. Default is 1024");

  if (not FileSystemDiskExt::EXTENSION_ID.valid()) {
    FileSystemDiskExt::EXTENSION_ID = simgrid::s4u::Disk::extension_create<FileSystemDiskExt>();
    simgrid::s4u::Disk::on_creation_cb(&on_disk_creation);
  }

  if (not FileDescriptorHostExt::EXTENSION_ID.valid()) {
    FileDescriptorHostExt::EXTENSION_ID = simgrid::s4u::Host::extension_create<FileDescriptorHostExt>();
    simgrid::s4u::Host::on_creation_cb(&on_host_creation);
  }
  simgrid::s4u::Engine::on_platform_created_cb(&on_platform_created);
}

sg_file_t sg_file_open(const char* fullpath, void* data)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return simgrid::s4u::File::open(fullpath, data);
}

sg_size_t sg_file_read(sg_file_t fd, sg_size_t size)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return fd->read(size);
}

sg_size_t sg_file_write(sg_file_t fd, sg_size_t size)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return fd->write(size);
}

void sg_file_close(sg_file_t fd)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  fd->close();
}

/** Retrieves the path to the file
 * @ingroup plugin_filesystem
 */
const char* sg_file_get_name(const_sg_file_t fd)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  xbt_assert((fd != nullptr), "Invalid file descriptor");
  return fd->get_path();
}

/** Retrieves the size of the file
 * @ingroup plugin_filesystem
 */
sg_size_t sg_file_get_size(const_sg_file_t fd)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return fd->size();
}

void sg_file_dump(const_sg_file_t fd)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  fd->dump();
}

/** Retrieves the user data associated with the file
 * @ingroup plugin_filesystem
 */
void* sg_file_get_data(const_sg_file_t fd)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return fd->get_data<void>();
}

/** Changes the user data associated with the file
 * @ingroup plugin_filesystem
 */
void sg_file_set_data(sg_file_t fd, void* data)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  fd->set_data(data);
}

/**
 * @brief Set the file position indicator in the sg_file_t by adding offset bytes to the position specified by origin (either SEEK_SET, SEEK_CUR, or SEEK_END).
 * @ingroup plugin_filesystem
 *
 * @param fd : file object that identifies the stream
 * @param offset : number of bytes to offset from origin
 * @param origin : Position used as reference for the offset. It is specified by one of the following constants defined
 *                 in \<stdio.h\> exclusively to be used as arguments for this function (SEEK_SET = beginning of file,
 *                 SEEK_CUR = current position of the file pointer, SEEK_END = end of file)
 */
void sg_file_seek(sg_file_t fd, sg_offset_t offset, int origin)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  fd->seek(offset, origin);
}

sg_size_t sg_file_tell(const_sg_file_t fd)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return fd->tell();
}

void sg_file_move(const_sg_file_t fd, const char* fullpath)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  fd->move(fullpath);
}

void sg_file_unlink(sg_file_t fd)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  fd->unlink();
  fd->close();
}

/**
 * @brief Copy a file to another location on a remote host.
 * @ingroup plugin_filesystem
 *
 * @param file : the file to move
 * @param host : the remote host where the file has to be copied
 * @param fullpath : the complete path destination on the remote host
 * @return If successful, the function returns 0. Otherwise, it returns -1.
 */
int sg_file_rcopy(sg_file_t file, sg_host_t host, const char* fullpath)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return file->remote_copy(host, fullpath);
}

/**
 * @brief Move a file to another location on a remote host.
 * @ingroup plugin_filesystem
 *
 * @param file : the file to move
 * @param host : the remote host where the file has to be moved
 * @param fullpath : the complete path destination on the remote host
 * @return If successful, the function returns 0. Otherwise, it returns -1.
 */
int sg_file_rmove(sg_file_t file, sg_host_t host, const char* fullpath)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return file->remote_move(host, fullpath);
}

sg_size_t sg_disk_get_size_free(const_sg_disk_t d)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return d->extension<FileSystemDiskExt>()->get_size() - d->extension<FileSystemDiskExt>()->get_used_size();
}

sg_size_t sg_disk_get_size_used(const_sg_disk_t d)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return d->extension<FileSystemDiskExt>()->get_used_size();
}

sg_size_t sg_disk_get_size(const_sg_disk_t d)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return d->extension<FileSystemDiskExt>()->get_size();
}

const char* sg_disk_get_mount_point(const_sg_disk_t d)
{
  xbt_assert(FileSystemDiskExt::EXTENSION_ID.valid(), "Please sg_storage_file_system_init() to initialize this plugin.");
  return d->extension<FileSystemDiskExt>()->get_mount_point();
}
