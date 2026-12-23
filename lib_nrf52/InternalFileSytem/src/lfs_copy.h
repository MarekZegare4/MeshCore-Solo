#pragma once
// Files from one mounted littlefs into another (InternalFileSystem.cpp's move;
// test/test_lfs_migrate). A file that doesn't get over, unreadable or with no
// room for it, is left out whole: the others still come. lfs.h comes before
// this: its path isn't the same in the firmware and in the test.

#include <string.h>

// One file, over what is at the same path there. False: nothing there of it.
static bool lfs_copy_file (lfs_t* from, lfs_t* to, const char* path)
{
  lfs_file_t in, out;
  if ( lfs_file_open(from, &in, path, LFS_O_RDONLY) ) return false;
  int err = lfs_file_open(to, &out, path, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC);
  bool const made = !err;
  if ( made )
  {
    uint8_t buf[64];
    lfs_ssize_t n;
    while ( (n = lfs_file_read(from, &in, buf, sizeof(buf))) > 0 )
    {
      if ( lfs_file_write(to, &out, buf, n) != n ) { n = LFS_ERR_IO; break; }
    }
    if ( n < 0 ) err = (int) n;
    int const cerr = lfs_file_close(to, &out);
    if ( !err ) err = cerr;
  }
  lfs_file_close(from, &in);
  if ( err && made ) lfs_remove(to, path);
  return !err;
}

// The tree at path, depth first, but for the file `had` (NULL: none): how many
// files and directories were left out. path is extended in place (cap bytes);
// info is shared by every level.
static int lfs_copy_tree (lfs_t* from, lfs_t* to, char* path, size_t cap, struct lfs_info* info, const char* had)
{
  lfs_dir_t dir;
  if ( lfs_dir_open(from, &dir, path) ) return 1;
  size_t const len = strlen(path);
  bool const root = (len == 1);
  int lost = 0, rc;
  while ( (rc = lfs_dir_read(from, &dir, info)) > 0 )
  {
    if ( !strcmp(info->name, ".") || !strcmp(info->name, "..") ) continue;
    size_t const at = root ? len : len + 1;
    if ( at + strlen(info->name) + 1 > cap ) { lost++; continue; }
    path[len] = '/';
    strcpy(path + at, info->name);

    if ( info->type == LFS_TYPE_DIR )
    {
      int const err = lfs_mkdir(to, path);
      if ( err == LFS_ERR_OK || err == LFS_ERR_EXIST ) lost += lfs_copy_tree(from, to, path, cap, info, had);
      else lost++;
    }
    else if ( !had || strcmp(path, had) )
    {
      if ( !lfs_copy_file(from, to, path) ) lost++;
    }
    path[len] = 0;
    if ( root ) path[0] = '/';
  }
  lfs_dir_close(from, &dir);
  return lost + (rc < 0 ? 1 : 0);
}
