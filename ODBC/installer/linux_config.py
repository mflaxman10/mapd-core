from __future__ import print_function
from argparse import ArgumentParser, FileType
import sys
import os

def process(ini_file, out_file):
  with open(out_file, 'w') as  out_file:
    for line in ini_file:
      key_str = None
      key_str = line[line.find('<'):line.find('>')]
      if key_str is not None and len(key_str) > 0:
        key_str = key_str[1:]
        value = os.environ.get(key_str)
        if value is None:
          value = Args.Default_values.get(key_str, None)
          if value is None:
            print('ERROR. NOT CHANGING', key_str)
        if value is not None:
          line = line[:line.find('<')] + value + line[line.find('>') + 1:]
      out_file.write(line)
      

def doit(args):
  for ini_file in args.arg.input_files:
    out_file = os.path.basename(ini_file.name)
    # insert a dot and remove trailing skeleton string if present
    if out_file.endswith('.skeleton'):
      out_file = out_file[:-len('.skeleton')]
    # remove trailing test string if present
    if out_file.endswith('.test'):
      out_file = out_file[:-len('.test')]
    out_file = '.' + out_file

    home_file = os.path.join(Args.Default_values['HOME'], out_file)
    out_dir = os.path.join(args.arg.cmake_binary_dir, 'Config')
    if not os.path.isdir(out_dir):
      os.mkdir(out_dir) 
    out_file = os.path.join(out_dir, out_file)
    process(ini_file, out_file)
    if os.path.isfile(home_file):
      os.remove(home_file)
    os.symlink(os.path.realpath(out_file), home_file) 


class Args(ArgumentParser):

  Default_values = {
    'USER_PASSWORD' : 'HyperInteractive',
    'USER_ID' : 'mapd',
    'SERVER_HOSTNAME': 'localhost',
    'SERVER_NAME': 'ERROR_IN_CONFIG',
    'SERVER_PORT': '9091',
    'DATABASE_NAME': 'mapd',
    'FULL_NAME_ODBC_TRACE_FILE': '/tmp/odbc_trace.log',
    'PATH_TO_OMNISCI_LOGFILE': '/tmp',
    'PATH_TO_SIMBA_LOGFILE': '/tmp',
    'PROTOCOL': 'BINARY',
    'EMPTY_PATH' : ''
  }
  def __init__(self):
    super(Args, self).__init__('XXX')

    self.add_argument('--cmake_binary_dir','-o', nargs='?', action='store', type=str)
    self.add_argument('--input_files','-i', nargs='+', action='store', type=FileType('r'))
    self.arg = self.parse_args()
    if not os.path.isdir(self.arg.cmake_binary_dir):
      self.error('--input_dir param [' + self.arg.cmake_binary_dir + '] is not a directory')

    path_to_ca = os.path.join(self.arg.cmake_binary_dir, '..', 'odbc_test', 'resources', 'server.crt')
    path_to_ca = os.path.realpath(path_to_ca);
    Args.Default_values['PATH_TO_SERVER_CA_CERT'] = path_to_ca

    path_to_library = os.path.join(self.arg.cmake_binary_dir, 'libOmniSciODBC.so')
    path_to_library = os.path.realpath(path_to_library);
    Args.Default_values['PATH_TO_LIBRARY'] = path_to_library   

    path_to_errmsgs = os.path.join(self.arg.cmake_binary_dir,
                                   '..',
                                   'DataAccessComponents',
                                   'ErrorMessages')
    path_to_errmsgs = os.path.realpath(path_to_errmsgs);
    Args.Default_values['PATH_TO_ERRORMESSAGE_DIR'] = path_to_errmsgs   

    # store real path to home (minus trailing '~') to create sym links
    Args.Default_values['HOME'] = os.getenv("HOME")

if __name__ == "__main__":
  args = Args()
  doit(args)
