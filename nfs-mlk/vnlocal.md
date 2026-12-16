# Cloud Local File System
The purpose of this file system design is to represent a local file system in a format where snapshots of the file system can be efficiently written back to a cloud file store like OneDrive, Google Drive, or Amazon S3.

As such, CLFS writes groups of inodes and multiple small files out in coalesced data files, so that the write operations to the cloud are comprised of relatively large (say 10 MB) files.  We expect that in general, writing one 10 MB file will be handled more efficiently and with less throttling than writing 10,000 1KB files.

CLFS supports multiple snapshots efficiently, so that a new snapshot only stores the differences from its predecessor.  Generally, the cloud will only contain partially uploaded complete snapshots, or fully uploaded complete snapshots, with at most one partially uploaded snapshot present at any given time.

Optionally, CLFS allows cross-directory hard links, but for file systems that allow these links, certain file system repair tasks are more expensive.  Most applications are prepared to handle failures of hard link operations where the source and target parent directories differ.


## Basic Format
Each file system is represented as a specific directory in the provided bucket.  The contents of the bucket are a VolumeHeader file, a number of Inode files storing ranges of inodes, and a number of data files, each representing either a range of data blocks, or a set of small data files that a cloud store would store very inefficiently.

There are two types of files in the underlying file system representation: inode files and data files.  Inode files store ranges of inodes, numbered with "small" integers.  An inode file may store a range of 1K to 8K inodes, with the inode being fixed length of 1KB.  An inode typically contains reference to data and/or metadata components, and these components can be found based on their file names.

Data for large files is store in data files named by <file handle>.<start range>.<end range>.snapshotId.  The inode for a file gives the number of bytes in each range for that specific file, allowing CLFS to generate the expected file names for a given range.

For small files, file data is stored as a range of bytes in a collection file with a header and a trailer around each file's contents.  The header contains a magic number and the number of bytes in the fragment, some flags, and the file handle of the file whose data this fragment is.  The trailer contains a different magic number, the number of free and total bytes and fragments in the fragment file.  When a fragment is freed, a new fragment with the same file handle is appended to the original fragment file, with a flag indicating the fragment is deleted, and with an updated trailer giving the new number of fragments and bytes, both deleted and active.

Fragments are versioned, so we can double check that a fragment we encounter really matches the file.

Inodes are stored in file named Inode.<start-inode>.<end-inode>.  The default range is found in a file called VolumeHeader, of which there is a single instance in the file system.

Directories are just inodes with a special type, storing (name, inode) pairs.

## Journaling and Consistency

There are some consistency requirements for the local CLFS system, and other consistency requirements for the data pushed back into buckets.

### Local Consistency

There are several requirements for local file system consistency:

- create should create a directory entry and at least a zero byte file.  We shouldn't leak inodes if a crash occurs at an innoprtune time.
- mkdir should create a well structured directory, or nothihg at all.
- rename should be atomic.
- delete should not leak inodes, or leave a damaged visible inode.
- hard link and delete should update file link counts correctly.

To implement these requirements, we journal updates to the associated metadata: the directory files, inode files and any associated tracking metadata, such as a potential inode number allocation bitmap.

One design option is using (fileId, physical offset) for the location of an update, and raw bytes for a description of the update.

Another design option would be for update records to specify operations in terms of operations, such as adding a name to a directory, or allocating an inode for a file.  Depending upon the metadata associated with these operations, this might be quite complex to replay when only some of the updates from these changes have made it to stable storage.

We choose the physical offset scheme for logging operations for CLFS, as the work is relatively well understood by this author.

### Cloud Consistency

Cloud consistency is managed much more simply: we only require consistence for completed snapshots, which are unchanging.  The active file system may store data in the cloud for space savings, but there are no consistency requirements for the set of data files migrated to the cloud.

Once a snapshot is completed, the files and inodes not already stored in the cloud bucket get uploaded, and the snapshot in the cloud is marked as complete.

## Snapshot Representation
Snapshots are numbered with increasing integers start at 1.  When a file, whether inode, directory or file is modified, the updated file is written with the currently active file system's snapshot ID.

When referencing a file in the active snapshot, if CLFS can't find it in the current snapshot, it looks backwards at smaller snapshot indices until it either finds one, or none exists.  It then can read the data from that snapshot file.

When referencing a file in an older snapshot, we just start with the specific snapshot and look again at older snapshots.

If a snapshot is removed, CLFS should check if the next newest snapshot has a 

## Uploading

## Downloading and Space Reclamation

## Local FS Repair

## Cloud Repair

**Foo**
```mermaid
block
  columns 3
  ui["Frontend UI"]:1 api["API Gateway"]:2
  space
  db[("Primary DB")] cache(("Redis Cache"))
  block:Backend:2
    columns 2
    API["API Gateway"]
    Worker["Background Worker"]
  end
  ui --> db
  api --> db
  api --> cache
  ui --> Backend
  ```
